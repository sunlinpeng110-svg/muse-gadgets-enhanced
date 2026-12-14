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

#pragma once

/*
 * The flash clip transport (Muse Charm style): a prerecorded H.264 clip of
 * the assistant's face, embedded in the app binary, played as the idle face
 * on boards with a display. It is a muse_video transport like the Wi-Fi one
 * (muse_video_wifi.c), except its sender lives in the firmware: a feeder
 * task loops the embedded clip into its own ring.
 *
 * Behaviour (DESIGN.md §4): while the "Video face" setting is on and the
 * gadget is idle on the home face, the clip plays instead of the pixel
 * avatar; any menu, call, lock or dark screen disarms it and the pixel face
 * comes back. A turn's start closes it (muse_face_clip_on_turn_start), so
 * listening / thinking / speaking always show the pixel avatar, whose mouth
 * follows the voice. The phone's video wins over the clip (the idle hook
 * disarms while a menu is open).
 *
 * Which clip is embedded is the one line in CMakeLists.txt (MUSE_FACE_CLIP):
 * v4 (8 s, default) or v1 (4 s). The C code only ever sees the fixed name
 * face_clip.h264 in the build directory.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Register the transport and start its feeder task. Call once, under
 * #if CONFIG_MUSE_VIDEO, beside muse_video_wifi_start() in muse_app.c.
 * A board with no video panel refuses quietly (no transport). */
void muse_face_clip_start(void);

/* True while the clip's stream is the live one (the panel shows the video
 * face). Used by the turn-start hook so it never closes a phone video. */
bool muse_face_clip_is_live(void);

/* The UI frame tick's idle hook (muse_ui.c): runs the 30 s farewell play
 * (below) and closes the clip at its end, darkening the screen. The clip
 * never loops on the idle home face. now is the tick's time, unused. */
void muse_face_clip_idle_tick(int64_t now);

/* The sleep timeout arrived (muse_input.c check_sleep): true defers the
 * screen-off while the farewell clip plays for 30 s, after which the idle
 * tick turns the screen off. False sleeps as usual (setting off, not on
 * the idle home face, or the farewell already played this idle stretch). */
bool muse_face_clip_sleep_defer(void);

/* Farewell deadline check for the input task (muse_input.c check_sleep,
 * every 100 ms): while the clip plays, LVGL is held for the video, so the
 * UI frame tick — and with it muse_face_clip_idle_tick — stops running and
 * cannot end the play. This check runs regardless: once the 30 s are up it
 * closes the clip, darkens the screen and returns true. */
bool muse_face_clip_farewell_check(void);

/* A tap or button press during the farewell play stops it at once; the
 * gadget stays awake on the pixel face. No-op when not playing. */
void muse_face_clip_user_stop(void);

/* The screen really went dark (muse_ui.c update_sleep): close the video so
 * the gadget can sleep (the show task would otherwise poke once a second
 * forever). The idle hook re-arms it on wake. */
void muse_face_clip_on_sleep(void);

/* A turn started (muse_call.c start_call): close the video face, but only
 * when the clip is the live stream. The pixel avatar takes over for the
 * listening / thinking / speaking states. */
void muse_face_clip_on_turn_start(void);

#ifdef __cplusplus
}
#endif
