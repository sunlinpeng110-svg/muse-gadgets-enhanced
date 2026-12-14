/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "muse_face_clip.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "muse_call.h"
#include "muse_mem.h"
#include "muse_menu.h"
#include "muse_passcode.h"
#include "muse_settings.h"
#include "muse_state.h"
#include "muse_ui.h"
#include "muse_video.h"
#include "muse_vstream.h"

static const char *TAG = "muse_face_clip";

/*
 * The clip, embedded by CMakeLists.txt under the fixed build-dir name
 * face_clip.h264 (see MUSE_FACE_CLIP there: v4, 8 s, is the default; v1,
 * 4 s, is the spare). A fixed name gives fixed symbols.
 *
 * Wire format (protocols/VIDEO.md): each frame is an 8-byte header
 * [0x56][flags: bit0=keyframe][frame number u16 LE][AU length u32 LE]
 * followed by one Annex B access unit. The whole clip has a single IDR at
 * frame 0 (SPS+PPS first), so replaying from the start is always a clean
 * restart. The file's baked frame numbers run 0..191 (v4); the feeder
 * rewrites them with a monotonic counter, since the show task reads a
 * jump backwards as heavy frame loss.
 */
extern const uint8_t _binary_face_clip_h264_start[];
extern const uint8_t _binary_face_clip_h264_end[];

#define FACE_CLIP_PREFILL 12   /* frames fed before the first freed credit (~38 KB in a 128 KB ring) */
#define FACE_CLIP_MAX_AU (128 * 1024)
#define FACE_CLIP_CREDITS 64   /* counting semaphore ceiling: prefill + freed, never binding */

static muse_vstream_t s_ring;
static SemaphoreHandle_t s_credit;     /* one per decoded frame (freed) + prefill */
static SemaphoreHandle_t s_run_gate;   /* the feeder parks here between streams */
static volatile bool s_armed;          /* the idle hook wants the face on */
/* Farewell play (user spec, 2026-12-14): the clip no longer loops on the
 * idle home face. When the sleep timeout arrives it plays once for
 * FAREWELL_US, then the screen goes off. A tap or button press (any poke)
 * stops it at once and the gadget stays awake on the pixel face. */
#define FAREWELL_US (30LL * 1000000LL)
static volatile bool s_farewell;       /* the 30 s pre-sleep play is running */
static volatile int64_t s_farewell_until_us;
static volatile bool s_farewell_done;  /* already played for this idle stretch */
static void on_poke(void);             /* below: stops the farewell play */
static volatile bool s_streaming;      /* this transport's stream is the live one */
static volatile bool s_feeder_run;     /* the feeder is feeding this stream */
static volatile bool s_want_keyframe;  /* the decoder asked for a keyframe: restart at the IDR */
static volatile uint32_t s_off;        /* read offset into the embedded clip */
static volatile uint16_t s_frame_no;   /* monotonic frame number, rewritten into each header */

typedef enum { FRAME_OK, FRAME_NOROOM, FRAME_BAD } frame_rc_t;

/* One frame from the embedded clip into the ring, header first. Only the
 * feeder calls this, so no lock: the decoder is the ring's only consumer. */
static frame_rc_t write_one_frame(void)
{
    const uint8_t *blob = _binary_face_clip_h264_start;
    size_t blob_len = (size_t)(_binary_face_clip_h264_end - _binary_face_clip_h264_start);
    if (s_off + MUSE_VIDEO_FRAME_HEADER_LEN > blob_len) {
        s_off = 0;
    }
    const uint8_t *h = blob + s_off;
    if (h[0] != MUSE_VIDEO_FRAME_MAGIC) {
        return FRAME_BAD;
    }
    uint32_t len = (uint32_t)h[4] | ((uint32_t)h[5] << 8) | ((uint32_t)h[6] << 16) | ((uint32_t)h[7] << 24);
    if (len == 0 || len > FACE_CLIP_MAX_AU || s_off + MUSE_VIDEO_FRAME_HEADER_LEN + len > blob_len) {
        return FRAME_BAD;
    }
    if (muse_vstream_available(&s_ring) < MUSE_VIDEO_FRAME_HEADER_LEN + len) {
        return FRAME_NOROOM;
    }
    uint8_t hdr[MUSE_VIDEO_FRAME_HEADER_LEN];
    memcpy(hdr, h, sizeof(hdr));
    hdr[2] = (uint8_t)(s_frame_no & 0xff);
    hdr[3] = (uint8_t)((s_frame_no >> 8) & 0xff);
    s_frame_no++;
    muse_vstream_write(&s_ring, hdr, sizeof(hdr));
    muse_vstream_write(&s_ring, h + MUSE_VIDEO_FRAME_HEADER_LEN, len);
    muse_video_wake();   /* the decoder polls every 2 ms anyway; this wakes it at once */
    s_off += MUSE_VIDEO_FRAME_HEADER_LEN + len;
    if (s_off >= blob_len) {
        s_off = 0;   /* the clip is a ping-pong loop: its last frame neighbours its first */
    }
    return FRAME_OK;
}

/* The feeder lives for the life of the firmware (one task, PSRAM stack) and
 * parks on s_run_gate between streams; creating and deleting a task on every
 * arm/disarm would churn for nothing. */
static void feeder_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (xSemaphoreTake(s_run_gate, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        while (s_feeder_run) {
            if (muse_state_asleep()) {
                /* Asleep mid-stream (the close racing us): feed nothing, so
                 * no picture arrives to wake the screen again. */
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            if (xSemaphoreTake(s_credit, pdMS_TO_TICKS(50)) != pdTRUE) {
                continue;
            }
            if (!s_feeder_run) {
                break;
            }
            if (s_want_keyframe) {
                s_want_keyframe = false;
                s_off = 0;   /* the IDR is at the clip's start */
            }
            frame_rc_t rc = write_one_frame();
            if (rc == FRAME_BAD) {
                ESP_LOGE(TAG, "clip unreadable at offset %u: stopping the stream", (unsigned)s_off);
                muse_video_close();
                break;
            }
            if (rc == FRAME_NOROOM) {
                xSemaphoreGive(s_credit);   /* keep the credit: try again on the next one */
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
        }
        /* Stream over: drain leftover credits so the next stream starts clean. */
        while (xSemaphoreTake(s_credit, 0) == pdTRUE) {
        }
    }
}

static void stop_stream(void)
{
    s_streaming = false;
    s_feeder_run = false;
    muse_vstream_stop(&s_ring);
}

/* ---- the transport (muse_video's side) ---------------------------------- */

static void on_freed(const muse_video_status_t *st)
{
    (void)st;
    if (s_streaming) {
        xSemaphoreGive(s_credit);   /* the decoder took a frame: room for one more */
    }
}

static void on_keyframe(void)
{
    if (!s_streaming) {
        return;
    }
    s_want_keyframe = true;
    xSemaphoreGive(s_credit);   /* wake the feeder at once: the decoder is waiting on the IDR */
}

static void on_stop(void)
{
    stop_stream();   /* idempotent: muse_video_close calls request(false) first, then this */
}

static bool has_client(void)
{
    return true;   /* the clip is always here; the menu's "Ready" reads this too */
}

static void on_request(bool want);   /* below: it begins the stream, so it needs the table */

static const muse_video_transport_t s_transport = {
    .name = "face_clip",
    .ring = &s_ring,
    .freed = on_freed,
    .keyframe = on_keyframe,
    .stop = on_stop,
    .request = on_request,
    .has_client = has_client,
};

static void on_request(bool want)
{
    if (!want) {
        s_armed = false;
        stop_stream();
        return;
    }
    if (!s_armed || s_streaming) {
        return;
    }
    muse_vstream_start(&s_ring);
    muse_video_params_t p = {
        .codec = MUSE_VIDEO_CODEC_H264,
        .width = 240,
        .height = 240,
        .fps = 24,
        .kbps = 700,
        .playout_ms = 200,
        .tiles = 1,
        .content = MUSE_VIDEO_CONTENT_VIDEO,
        .face = true,
    };
    if (!muse_video_begin(&s_transport, &p)) {
        muse_vstream_stop(&s_ring);
        return;   /* busy or the panel isn't up: the idle hook tries again next tick */
    }
    s_streaming = true;
    s_feeder_run = true;
    s_off = 0;
    s_frame_no = 0;   /* frame numbers run from 0 at each stream's start (VIDEO.md) */
    for (int i = 0; i < FACE_CLIP_PREFILL; i++) {
        xSemaphoreGive(s_credit);
    }
    xSemaphoreGive(s_run_gate);
}

/* ---- public -------------------------------------------------------------- */

void muse_face_clip_start(void)
{
    const muse_video_caps_t *c = muse_video_caps();
    if (!c) {
        ESP_LOGI(TAG, "this panel can't show video: no face clip");
        return;
    }
    uint32_t size = muse_video_buffer_size();   /* CONFIG_MUSE_VIDEO_BUFFER, 128 KB by default */
    uint8_t *buf = heap_caps_malloc(size, MUSE_BIG_CAPS);
    s_credit = xSemaphoreCreateCounting(FACE_CLIP_CREDITS, 0);
    s_run_gate = xSemaphoreCreateBinary();
    if (!buf || !s_credit || !s_run_gate) {
        ESP_LOGE(TAG, "no memory for the face clip ring");
        free(buf);
        return;
    }
    muse_vstream_init(&s_ring, buf, size, size / 2 < FACE_CLIP_MAX_AU ? size / 2 : FACE_CLIP_MAX_AU);
    muse_video_add_transport(&s_transport);
    muse_state_set_poke_listener(on_poke);   /* any tap/button poke stops the farewell play */
    if (xTaskCreatePinnedToCoreWithCaps(feeder_task, "face_clip", 4096, NULL, 5, NULL, 0, MUSE_BIG_CAPS) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the face clip feeder task");
    }
}

bool muse_face_clip_is_live(void)
{
    return s_streaming;
}

static bool home_idle(void)
{
    return muse_settings_video_face() && !muse_state_asleep() && !muse_menu_is_open() &&
           muse_call_phase(NULL) == MUSE_CALL_NONE && !muse_passcode_locked() && !muse_ui_dark();
}

void muse_face_clip_idle_tick(int64_t now)
{
    (void)now;
    /* Activity since the last farewell: the next sleep timeout may play it
     * again. (The timeout itself is muse_input's check_sleep, which asks
     * muse_face_clip_sleep_defer() before darkening the screen.) */
    int after = muse_settings_sleep_s();
    if (after && muse_state_idle_secs() < (float)after) {
        s_farewell_done = false;
    }
    if (!s_farewell) {
        if (s_streaming) {
            muse_video_close();   /* no continuous play: the pixel face is the idle face */
        }
        return;
    }
    if (!home_idle()) {
        s_farewell = false;   /* setting off, menu, call, lock or dark: stop, no forced sleep */
        if (s_streaming) {
            muse_video_close();
        }
        return;
    }
    if (esp_timer_get_time() >= s_farewell_until_us) {
        s_farewell = false;
        s_farewell_done = true;
        if (s_streaming) {
            muse_video_close();
        }
        ESP_LOGI(TAG, "farewell play done: screen off");
        muse_state_set_asleep(true);
        return;
    }
    if (!muse_video_is_open()) {
        s_armed = true;
        muse_video_open();   /* asks every transport; the clip begins, the phone's doesn't */
    }
}

/* check_sleep reached the timeout: play the farewell instead of darkening
 * at once. True means "defer sleep" (playing, or already playing); the
 * idle tick darkens the screen when the 30 s are up. */
bool muse_face_clip_sleep_defer(void)
{
    if (s_farewell) {
        return true;
    }
    if (s_farewell_done || !home_idle()) {
        return false;
    }
    s_farewell = true;
    s_farewell_until_us = esp_timer_get_time() + FAREWELL_US;
    ESP_LOGI(TAG, "sleep timeout: farewell play for 30 s, then screen off");
    return true;
}

/* Deadline enforcement from the input task: the idle tick cannot do it,
 * because LVGL (and its frame timer) is held while the video owns the
 * panel, so the tick stops for the whole play and the clip looped forever.
 * check_sleep calls this every 100 ms instead. */
bool muse_face_clip_farewell_check(void)
{
    if (!s_farewell || esp_timer_get_time() < s_farewell_until_us) {
        return false;
    }
    s_farewell = false;
    s_farewell_done = true;
    if (s_streaming) {
        muse_video_close();
    }
    ESP_LOGI(TAG, "farewell play done: screen off");
    muse_state_set_asleep(true);
    return true;
}

/* A tap or button press during the farewell stops it immediately; the
 * gadget stays awake on the pixel face (the press poked, so the sleep
 * timer runs from there and the next timeout plays it again). */
void muse_face_clip_user_stop(void)
{
    if (!s_farewell) {
        return;
    }
    s_farewell = false;
    s_farewell_done = false;
    ESP_LOGI(TAG, "farewell play stopped by the user");
    if (s_streaming) {
        muse_video_close();
    }
    muse_state_poke();
}

static void on_poke(void)
{
    muse_face_clip_user_stop();
}

void muse_face_clip_on_sleep(void)
{
    s_farewell = false;
    if (s_streaming) {
        muse_video_close();
    }
}

void muse_face_clip_on_turn_start(void)
{
    s_farewell = false;
    if (s_streaming) {
        muse_video_close();   /* only the clip: a phone video is never the live stream here */
    }
}
