# muse-gadgets 功能升级版 / muse-gadgets Enhanced

基于 [facebookincubator/muse-gadget-sdk](https://github.com/facebookincubator/muse-gadget-sdk)
（Apache License 2.0）的增强固件，目标硬件为
**Waveshare ESP32-S3-Touch-AMOLED-1.75C**（1.75 英寸圆形 AMOLED 466×466，
32 MB Flash / 8 MB PSRAM，带麦克风与扬声器）。

Enhanced firmware based on
[facebookincubator/muse-gadget-sdk](https://github.com/facebookincubator/muse-gadget-sdk)
(Apache License 2.0) for the **Waveshare ESP32-S3-Touch-AMOLED-1.75C**
(1.75" round AMOLED 466×466, 32 MB flash / 8 MB PSRAM, mic + speaker).

本仓库不包含任何个人账号信息：SDK 令牌、语音合成 API key、Wi-Fi 与代理配置
均为空，需按下方说明填入你自己的。
This repo contains no personal account data: SDK token, TTS API key, Wi-Fi
and proxy settings are all empty — fill in your own as described below.

## 亮点功能 / Highlights

- **息屏美女视频展示**：待机息屏时自动播放 30 秒视频脸再息屏，
  点按屏幕或按按钮立即停止。
  **Screen-off video face**: plays a 30 s video face at sleep timeout,
  then turns the screen off; tap or button stops it instantly.
- **回复字体变大、字体居中**：回复字幕放大一倍（32px）、居中显示，圆屏看得清。
  **Bigger, centered reply text**: captions at 2× size (32 px), centered.
- **非蓝牙模式 · 网络语音播报**：不连手机蓝牙，板子走 Wi-Fi 网络把回复
  合成语音播报出来，**支持中文和英文**（自动识别语言）。
  **No Bluetooth needed · network voice broadcast**: replies are spoken
  aloud over Wi-Fi via cloud TTS, **Chinese and English supported**
  (language auto-detected).
- **中文显示**：CJK 字体（Noto Sans SC），中文不再是方块。
  **Chinese captions**: CJK font (Noto Sans SC), no more tofu boxes.
- **5 分钟无操作自动关机** / **5-minute idle auto power-off**.
- **网络代理**（HTTP CONNECT / SOCKS5，按 SSID 保存）/
  **Network proxy** (HTTP CONNECT / SOCKS5, per-SSID).

![息屏美女视频展示 / Screen-off video face](docs/images/video-face.jpg)
![回复大字幕与语音播报 / Big centered captions + voice broadcast](docs/images/big-captions-tts.jpg)

## 相对原版固件的升级 / What's new vs upstream

1. **中文显示 / Chinese captions**：启用 CJK 回退字体（Noto Sans SC，
   GB2312 覆盖，抗锯齿）。`CONFIG_MUSE_CJK_FONT=y`、
   `CONFIG_MUSE_CJK_FONT_NOTO=y`（板级 overlay 已打开）。
2. **云端语音合成 / Cloud TTS**：回复经云端 TTS 合成后在板载扬声器播放，
   非蓝牙、纯网络模式；默认 AssemblyAI（OpenAI 兼容），中文 `language=zh`、
   英文 `en` 自动切换；失败/超时回退纯字幕。见「添加语音合成 API」。
   Replies are synthesized via cloud TTS and played on the speaker —
   no phone Bluetooth, network only; AssemblyAI by default
   (OpenAI-compatible), zh/en auto-switch, caption fallback on failure.
3. **大字幕居中 / Big centered captions**：32px、11 列 × 4 行居中，
   头像缩小上移让位。
4. **Video face**：息屏时间到播 30 秒视频脸后自动息屏；点按/按键停止；
   设置关闭则直接息屏。见「更换 face video」。
5. **5 分钟自动关机 / Idle auto-off**：触摸/按键/语音/唤醒词/到达的回复
   重置计时；满 5 分钟走 PMU 真关机（同长按电源键），充电中也关。
6. **网络代理 / Proxy**：保留原版 per-SSID 代理，账号 API 与 TTS 都走代理。
7. **自定义分区表 / Custom partitions** `esp32/partitions_muse_charm.csv`：
   双 app 槽各 7.875 MB，容纳 CJK 字体与视频素材。

## 实拍图 / Photos

![发送语音 / Sending voice note](docs/images/sending-voice-note.jpg)
*按住按钮发送语音 / Hold to send a voice note*

![表盘设置 / Watch face settings](docs/images/watch-face-settings.jpg)
*Watch face 设置，Video face 开关 / Video face toggle*

![设置菜单 / Settings](docs/images/settings.jpg)
*Settings 菜单 / Settings menu*

## 刷机 / Flashing

Release 提供合并固件 `muse-gadgets-enhanced-*.bin`。**重要：不要把合并包
直接写到 0x0，也不要 erase-flash**——会覆盖 0x11000 处的 NVS
（配对、Wi-Fi、代理、令牌）。分段刷：

**Important: never write the merged image at 0x0 and never erase-flash** —
that wipes NVS at 0x11000 (pairing, Wi-Fi, proxy, token). Flash in segments:

| 段 / Segment | 偏移 / Offset |
|---|---|
| bootloader | 0x0 |
| partition table | 0x10000 |
| otadata | 0x1d000 |
| app | 0x20000 |

构建后各段文件在 `esp32/build-muse-waveshare-s3-175c-gadget/`，
esptool 921600 波特率分段写入。配对与网络设置保留，无需重新配对；
官方 OTA 会覆盖本固件，升级后需重刷。
Segment files are in the build dir after building; flash with esptool at
921600 baud. Pairing/settings survive; official OTA overwrites this
firmware, so reflash after an OTA update.

## 添加 SDK 令牌 / Add your SDK token

1. 打开 https://gadgets.muse.ai/settings/sdk-tokens ，用 muse.ai 账号
   登录（Account → SDK tokens），勾选条款，Generate token，
   得到 `mgst_` 开头的令牌（免费）。
   Open the URL, sign in, accept terms, generate a token (`mgst_…`, free).
2. 写入板子（二选一 / either way）：
   - USB 串口发送 / serial: `>sdk_token=<你的令牌 / your token>`，
     回复 `@sdk_token ok` 并重启；
   - 或构建目录 `sdkconfig` 中设 `CONFIG_GADGET_SDK_TOKEN` 后重编译
     （只放本地 build 目录，勿提交仓库 / local build dir only, never commit).
3. 在 Muse App 完成配对；换令牌后长连接失败就重新配对一次。
   Pair in the Muse app; re-pair once if the link fails after a token change.

## 添加语音合成 API / Add a TTS API key

默认 AssemblyAI / AssemblyAI by default:

1. https://www.assemblyai.com 注册（新用户 50 美元免费额度，无需绑卡；
   15 美元/百万字，约 333 万字）。
   Sign up ($50 free credit, no card; $15 per 1M chars ≈ 3.33M chars).
2. 控制台创建 API key / create an API key in the console.
3. 构建目录 `sdkconfig` 中设置（勿提交 / never commit）:

   ```
   CONFIG_MUSE_TTS_ENABLE=y
   CONFIG_MUSE_TTS_API_KEY="<你的 key / your key>"
   CONFIG_MUSE_TTS_VOICE="aai-darla"
   ```

   - 接口 / endpoint `CONFIG_MUSE_TTS_URL`
     （默认 `https://tts.us.assemblyai.com/v1/openai/audio/speech`，
     任何 OpenAI 兼容 speech 接口均可 / any OpenAI-compatible endpoint）；
   - 模型 / model `CONFIG_MUSE_TTS_MODEL`（默认 `assemblyai-tts-1-1`）；
   - 音色 / voice `CONFIG_MUSE_TTS_VOICE`（默认 Darla 女声 `aai-darla`）；
   - 最长朗读字数 / max spoken chars `CONFIG_MUSE_TTS_MAX_CHARS`
     （默认 200，句末截断，字幕显示全文）。
4. 重编译刷机。无 key 时 TTS 自动禁用，只显示字幕。
   Rebuild and flash. Without a key, TTS is off and replies are captions only.

## 网络代理 / Network proxy

按 Wi-Fi SSID 保存代理，账号连接与 TTS 都走代理。USB 串口发送：
Per-SSID proxy for account traffic and TTS. Send over USB serial:

```
>wifi_proxy={"ssid":"你的WiFi名","proxy":{"type":"http","host":"代理IP","port":8080}}
```

- `type`: `http`（HTTP CONNECT）或 `socks5`；
- 查询 / query: `>wifi_proxy={"ssid":"你的WiFi名"}`；
- 关闭 / off: `proxy` 换成 `{"type":"off"}`；
- 成功回复 `saving` / `saved` 并重连 Wi-Fi。

免费公共代理寿命只有几天，失效换一个即可；敏感流量勿走不受信任代理。
Free public proxies die within days — just swap in a new one; keep
sensitive traffic off untrusted proxies.

## 更换 face video / Change the face video

视频脸是内嵌 H.264 裸流 / The face clip is an embedded raw H.264 stream:

- 当前 / current: `esp32/components/muse/face_clip_v4.h264`
  （240×240、24 fps、8 秒、首帧 IDR）；备用 / spare: `face_clip_v1.h264`（4 秒）；
- 切换改 `esp32/components/muse/CMakeLists.txt` 一行后重编译：
  `set(MUSE_FACE_CLIP "face_clip_v4.h264")`；
- 自己的视频转 240×240、24 fps、H.264 裸流（首帧 IDR、无 B 帧），例如
  Convert your own clip, e.g.
  `ffmpeg -i input.mp4 -vf scale=240:240,fps=24 -c:v libx264 -profile:v baseline -g 9999 -bf 0 -f h264 face_clip_custom.h264`，
  放到 `esp32/components/muse/` 并指向它；时长建议 4–8 秒，
  息屏播放 30 秒内循环数遍。
- 开关：Settings → Watch face → Video face（默认关，存 NVS）。
  Toggle in Settings → Watch face → Video face (off by default, in NVS).

## 从源码构建 / Build from source

需要 ESP-IDF **v6.0.3** / Requires ESP-IDF v6.0.3:

```sh
cd esp32
. /path/to/esp-idf-v6.0.3/export.sh
idf.py secure-generate-signing-key dev_signing_key.pem   # 首次 / first time only
tools/muse/board.sh build s3-gadget
```

构建目录 `esp32/build-muse-waveshare-s3-175c-gadget/`。
SDK 令牌与 TTS key 只写该目录 `sdkconfig`，勿写 overlay 或源码。
Token and TTS key go only in that dir's `sdkconfig`, never in overlays/source.

## 许可与归属 / License & attribution

基于 Meta 的
[facebookincubator/muse-gadget-sdk](https://github.com/facebookincubator/muse-gadget-sdk)，
Apache License 2.0（见 `LICENSE`、`NOTICE`）；第三方组件许可见
`esp32/licenses/`。社区增强版，与 Meta 官方无关。
Based on Meta's muse-gadget-sdk under Apache License 2.0 (see `LICENSE`,
`NOTICE`); third-party licenses in `esp32/licenses/`. Community build,
not affiliated with Meta.
