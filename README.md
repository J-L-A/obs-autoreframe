# obs-autoreframe

*[Leer en español](README.es.md)*

Automatic reframing for [OBS Studio](https://obsproject.com). Add the **Auto Reframe** filter to any video source (a webcam, a capture card, a media file) and it follows the faces or people in the shot with a smooth digital pan and zoom, like a camera operator would.

| What the plugin sees | What your audience sees (16:9) |
|---|---|
| ![Analysis view: every face is numbered and the blue box is the crop window](docs/images/analysis-view.jpg) | ![Result: the 16:9 crop that keeps all seven people in frame](docs/images/result-16x9.jpg) |

![Following person 3 in a 9:16 vertical output: analysis view on the left, result on the right](docs/images/follow-vertical.jpg)

*Above: Follow set to Person 3 with a 9:16 output. The chosen person is outlined in red, the other people in yellow, and the blue box is the crop window. Photo: NASA, public domain (see [image credits](#image-credits)).*

- **Faces or full bodies**: YuNet for faces, YOLOX-Nano for people. You can also track faces and fall back to bodies when no face is visible.
- **Choose who to follow**: pick a person from a numbered list in the filter properties, and the filter keeps following them even if they leave the frame for a moment. Or let it decide: keep everyone in frame, follow the largest person or follow the most centered one.
- **Motion styles**: one menu sets how the camera moves: Cinematic, Smooth, Responsive, Fast or Robotic. Each style is a speed curve (damped spring, ease in and out, ease out or linear) with matching timing and dead zone, and none of them overshoots. Choose Custom to set everything by hand. When everyone leaves, the framing holds for a moment and then returns to a wide shot.
- **Any output aspect ratio**: same as the source, 16:9, 9:16 (vertical), 1:1, 4:3, 4:5 or 21:9.
- **Light on resources**: detection runs on a background thread at a rate you choose (10 fps by default). On a modern CPU each detection takes about 15 ms. GPU inference is available through CoreML (macOS) and DirectML (Windows).
- **Hotkeys**: toggle reframing, lock onto a subject, release the lock, and switch between motion styles.
- **See what the plugin sees**: the filter preview can show the whole frame with the detections and the crop window. This analysis view never reaches your audience: while you stream, record, or run the virtual camera or replay buffer, the filter always outputs the clean result.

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
| Follow | *Everyone* uses the *With several subjects* mode below. Or pick *Person N (left / center / right)*: the numbers match the badges in the analysis view. A person who leaves briefly and comes back nearby is picked up again. *Refresh list* updates the people in view. |
| Preview | *What the plugin sees* (whole frame, detections, crop window), *Result with detections* or *Result only*. The analysis views are replaced by the result while OBS is live. |
| Motion style | Cinematic, Smooth (default), Responsive, Fast, Robotic or Custom. See [Motion styles](#motion-styles). |
| Track | Faces, people (full body), or faces with a fallback to people |
| With several subjects | Keep everyone in frame / follow the largest / follow the most centered |
| Output aspect ratio | Shape of the filter output. The largest window of that shape that fits the source is used. |
| Automatic zoom | Zoom so the subject fills the given share of the frame height. When off, a fixed zoom is used. |
| Face / person height in frame | How tight the framing is |
| Maximum zoom | Upper limit for the digital zoom (more zoom means less sharpness) |
| Face vertical position | Headroom: where the face sits in the frame, measured from the top |
| Speed curve | *Custom* style only. Natural (damped spring), ease in and out, ease out (fast start, soft stop) or linear (constant speed). |
| Pan / zoom move time | *Custom* style only. Roughly how long a move takes, in seconds. |
| Dead zone | *Custom* style only. Movements smaller than this share of the frame do not move the camera. |
| Hold framing after losing the subject | How long to wait before going back to the wide shot |
| Detection rate | Detections per second; higher reacts faster and uses more CPU |
| Inference device | CPU (default), or GPU through CoreML or DirectML |

### Motion styles

![Position over time for each motion style during a pan across a quarter of the frame](docs/images/motion-styles.png)

| Style | Speed curve | Pan across a quarter of the frame | Feel |
|---|---|---|---|
| Cinematic | Ease in and out | about 2.2 s | Slow and gentle, wide dead zone |
| Smooth (default) | Damped spring | about 1.4 s | Natural |
| Responsive | Damped spring | about 0.7 s | Reacts sooner |
| Fast / sports | Ease out | about 0.5 s | Stays close to the action, small dead zone |
| Robotic | Linear | about 1.2 s | Constant speed, like a motorised head |

With the ease-in-and-out and linear curves the speed is limited, so a longer move takes longer. The first zoom-in from the wide shot takes about 4 s with Cinematic and about 3 s with Robotic.

Each style has its own hotkey. Set them in **Settings → Hotkeys**, under the source the filter is on.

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

On macOS without Xcode, `tools/macos-dev.sh install` builds the plugin with the Command Line Tools against the installed OBS.app and copies it into your user plugins folder (close OBS first). Release builds still use the presets above.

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
4. The framer picks the subjects to frame, works out the ideal crop window, applies the dead zone, and moves the window towards it every frame along the chosen speed curve.
5. A shader samples that window with bilinear filtering and draws it at the output size.

## Roadmap

- v0.2: PTZ camera control (VISCA over IP and VISCA over serial) that uses the same tracking to move a real camera.

## Image credits

The reference images show the plugin running on *Expedition 64 inflight crew portrait* by NASA (public domain), via [Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Expedition_64_inflight_crew_portrait_(2).jpg). Its use here does not imply endorsement by NASA.

## License

GPL-2.0-or-later. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the bundled models and libraries.
