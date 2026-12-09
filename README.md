# Simple Video Editor

A minimalist video editor for Windows, written in C++. One video track, one audio track, a live preview and just the essentials: cut, move, trim, rotate, a few color adjustments and the audio volume. It is the companion of [Simple Recorder](https://github.com/breno-abreu/simple-recorder) and shares its look and feel.

## Building

Requirements: Visual Studio 2022 or newer with the "Desktop development with C++" workload (it already includes CMake, Ninja and vcpkg).

```
build.bat
```

The first build takes a while because vcpkg compiles FFmpeg (with x264 and dav1d). Later builds are fast.

Every build updates the **release version** at `release\SimpleVideoEditor.exe`. It is a single file with the fonts, icons and FFmpeg built in and no DLLs, so you can copy it anywhere. The version is shown in the status bar and in Properties → Details, and it is set in `CMakeLists.txt`.

## Usage

The app opens straight into an empty, untitled project. Drag video files onto the window (or press Ctrl+I) to import them. The first video sets the project's resolution and frame rate. Each new video is added at the end of the timeline, with its audio right below it. Audio-only files (music, narration) go into the audio track at the playhead.

| Action | How |
|---|---|
| Play / pause | **Space** (or click the preview) |
| Go to start / end | **Home** / **End** |
| Step one frame / one second | **← →** / **Shift + ← →** |
| Split clips at the playhead | **S** (or the scissors button). With a selection, only the selected tracks are split |
| Select | Click a clip's title bar to select it (**Ctrl+click** adds or removes clips). Or drag on the tracks to select a range; dragging across both tracks selects both. The video and audio tracks are independent |
| Delete selection | **Delete** (leaves a gap) · **Shift+Delete** (deletes and closes the gap) |
| Move a part | Drag a clip's title bar (it moves the whole selection), or **Ctrl+X** then **Ctrl+V** at the playhead. Moved clips overwrite what is underneath. Clips snap to the playhead and to other clips' edges |
| Move everything / sync | The ↔ button (or **M**) selects every clip in both tracks; drag any of them to move video and audio together, even before 0:00. Whatever ends up before 0:00 is hidden from playback and export, not deleted. **Esc** or **M** leaves this mode |
| Trim a clip | Drag its left or right edge |
| Copy / paste | **Ctrl+C** / **Ctrl+V** (pastes at the playhead, overwriting) |
| Select all | **Ctrl+A** |
| Rotate the video | The ↺ ↻ buttons in the side panel (90° steps, landscape ↔ portrait) |
| Color | Exposure, Contrast, Shadows, Highlights, Saturation, Temperature (blue ↔ yellow) and Tint (green ↔ magenta) sliders. Double-click resets; Ctrl+drag for fine control; the mouse wheel steps |
| LUT | "Load LUT (.cube)" applies a 3D LUT to the whole video, before the sliders. The × button removes it |
| Audio volume | Fader from −∞ to +24 dB. Double-click resets to 0 dB; Ctrl+drag for fine control; the mouse wheel changes 0.5 dB |
| Zoom | Ctrl or Alt + mouse wheel, Ctrl+= / Ctrl+- and Ctrl+0 (fit to screen) |
| Timeline height | Drag the line between the preview and the timeline (double-click resets it). It is saved for next time |
| Undo / redo | Ctrl+Z / Ctrl+Y |
| New / open / save / import / export | Ctrl+N / Ctrl+O / Ctrl+S (Ctrl+Shift+S = save as) / Ctrl+I / Ctrl+E |
| Cancel an import or export | **Esc** |

**Meter:** shows the audio after the volume fader while playing. The **CLIP** LED turns orange above −3 dBFS and red (latched) when the signal goes over 0 dBFS. Click it to clear. With the volume above 0 dB, the waveform turns red where it would clip.

**Formats it opens:** MP4, M4V, MOV, MKV, WebM, AVI, WMV, ASF, FLV, F4V, MPG/MPEG, VOB, TS, MTS, M2TS, 3GP, 3G2, MXF, OGV, DV, DivX/Xvid, RM/RMVB, Y4M, NUT, raw H.264/H.265/AV1 streams, GIF and more (H.264, HEVC, AV1, VP8, VP9, ProRes, DNxHD, MPEG-2/4 and many other codecs). Audio files: WAV, MP3, M4A, AAC, FLAC, OGG, Opus, WMA, AIFF, AC3 and others. Phone videos recorded upright are shown upright.

**Export (Ctrl+E):** you only choose the format:
- **MP4**: H.264 (CRF 18, visually lossless) + AAC 256 kbps. Plays everywhere.
- **Lossless (MKV)**: FFV1 (RGB, every pixel exactly as rendered) + FLAC 24-bit. For archiving or further editing. Files are large. They open in VLC, DaVinci Resolve and FFmpeg-based tools.

The export always uses the original resolution of the video, turned to portrait or landscape by the rotate buttons, from 0:00 to the end of the timeline, with the color adjustments and the volume applied.

**Project (`.svproj`):** a small text file with the paths of the media, the clips and the settings. The media files are not copied, so keep them where they are. If a file was moved, the app asks where it is when you open the project.

## Libraries and licenses (all free for personal use)

| Component | License |
|---|---|
| [FFmpeg](https://ffmpeg.org) (decoding, encoding, via vcpkg) | GPL (built with x264) |
| [x264](https://www.videolan.org/developers/x264.html) (H.264 encoder) | GPL |
| [dav1d](https://code.videolan.org/videolan/dav1d) (AV1 decoder) | BSD |
| [miniaudio](https://miniaud.io) (audio output, WASAPI) | Public domain / MIT-0 |
| [Dear ImGui](https://github.com/ocornut/imgui) (user interface) | MIT |
| [Font Awesome Free 6](https://fontawesome.com) (icons) | SIL OFL 1.1 (font) / CC BY 4.0 (icons) |
| [Inter](https://rsms.me/inter/) (text font) | SIL OFL 1.1 |
| [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) | zlib |
