# obs-autoreframe

*[Leer en español](README.es.md)*

Automatic reframing for [OBS Studio](https://obsproject.com). Add the **Auto Reframe** filter to any video source (a webcam, a capture card, a media file) and it follows the faces or people in the shot with a smooth digital pan and zoom, like a camera operator would.

- **Faces or full bodies**: YuNet for faces, YOLOX-Nano for people. You can also track faces and fall back to bodies when no face is visible.
- **Several people in the shot**: keep everyone in frame, follow the largest or the most centered person, or lock onto one person and keep following them.
- **Cinematic motion**: a dead zone ignores small movements, and critically damped smoothing gives the pan and zoom no jitter and no overshoot. When everyone leaves, the framing holds for a moment and then returns to a wide shot.
- **Any output aspect ratio**: same as the source, 16:9, 9:16 (vertical), 1:1, 4:3, 4:5 or 21:9.
- **Light on resources**: detection runs on a background thread at a rate you choose (10 fps by default). On a modern CPU each detection takes about 15 ms. GPU inference is available through CoreML (macOS) and DirectML (Windows).
- **Hotkeys**: toggle reframing, lock onto a subject and release the lock.
- **Debug views**: show the detections, or the full frame with the crop window drawn on it.

Windows, macOS and Linux; OBS Studio 30 or later.

## Installation

Download the package for your platform from [Releases](../../releases):

| Platform | Package |
|---|---|
| Windows | Unzip into `C:\ProgramData\obs-studio\plugins\` |
| macOS | Run the `.pkg` installer (macOS 13.4 or later) |
| Ubuntu / Debian | `sudo apt install ./obs-autoreframe-*.deb` |

Restart OBS, right-click a source, open **Filters**, and add **Auto Reframe** under *Effect Filters*.

## Settings

| Setting | What it does |
|---|---|
| Track | Faces, people (full body), or faces with a fallback to people |
| With several subjects | Keep everyone in frame / largest / most centered / locked subject |
| Lock onto current subject | In *locked* mode, picks the subject being followed, or the most centered one. If that person is lost briefly, the nearest subject is picked up again. |
| Output aspect ratio | Shape of the filter output. The largest window of that shape that fits the source is used. |
| Automatic zoom | Zoom so the subject fills the given share of the frame height. When off, a fixed zoom is used. |
| Face / person height in frame | How tight the framing is |
| Maximum zoom | Upper limit for the digital zoom (more zoom means less sharpness) |
| Face vertical position | Headroom: where the face sits in the frame, measured from the top |
| Pan / zoom smoothing | Roughly how long a move takes, in seconds |
| Dead zone | Movements smaller than this share of the frame do not move the camera |
| Hold framing after losing the subject | How long to wait before going back to the wide shot |
| Detection rate | Detections per second; higher reacts faster and uses more CPU |
| Inference device | CPU (default), or GPU through CoreML or DirectML |

## Building from source

The project uses the official [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate) build system. ONNX Runtime is downloaded automatically at configure time.

```sh
# macOS (requires Xcode 16+)
cmake --preset macos && cmake --build --preset macos

# Windows (Visual Studio 2022)
cmake --preset windows-x64 && cmake --build --preset windows-x64

# Ubuntu 24.04
cmake --preset ubuntu-x86_64 && cmake --build --preset ubuntu-x86_64
```

### Tests

The detection, tracking and framing code (`src/core`) does not depend on OBS and has its own test project:

```sh
cmake -S tests -B build_tests -DCMAKE_BUILD_TYPE=Release
cmake --build build_tests --config Release
ctest --test-dir build_tests -C Release --output-on-failure

# Run the models on an image (binary PPM)
./build_tests/detect_cli photo.ppm
```

## How it works

1. Every *1 / detection rate* seconds the filter renders the source into a small texture (longest side 640 px) and copies it to the CPU one frame later, so the GPU never stalls.
2. A worker thread runs the ONNX models (letterbox → inference → decode → NMS).
3. A lightweight IoU tracker gives each subject a stable ID between detections.
4. The framer picks the subjects to frame, works out the ideal crop window, applies the dead zone, and moves the window towards it with critically damped smoothing every frame.
5. A shader samples that window with bilinear filtering and draws it at the output size.

## Roadmap

- v0.2: PTZ camera control (VISCA over IP and VISCA over serial) that uses the same tracking to move a real camera.

## License

GPL-2.0-or-later. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the bundled models and libraries.
