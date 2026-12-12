# Third-party notices

obs-autoreframe is licensed under the GNU General Public License v2.0 or later
(see `LICENSE`). It bundles or downloads the following third-party components.

| Component | Used for | License | Source |
|---|---|---|---|
| YuNet face detector (`face_detection_yunet_2023mar.onnx`) | Face detection, shipped in `data/models/face_yunet_2023mar.onnx` | MIT, Copyright (c) 2020 Shiqi Yu | https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet |
| YOLOX-Nano (`yolox_nano.onnx`, release 0.1.1rc0) | Person detection, shipped in `data/models/person_yolox_nano.onnx` | Apache License 2.0, Copyright (c) 2021-2022 Megvii Inc. | https://github.com/Megvii-BaseDetection/YOLOX |
| ONNX Runtime 1.23.2 (1.23.0 DirectML build on Windows) | Neural network inference, shipped with the plugin binaries | MIT, Copyright (c) Microsoft Corporation | https://github.com/microsoft/onnxruntime |
| DirectML 1.15.4 (Windows only) | GPU inference on Windows | Microsoft DirectML license (redistributable) | https://www.nuget.org/packages/Microsoft.AI.DirectML |
| obs-plugintemplate | Build system and CI | GPL-2.0 | https://github.com/obsproject/obs-plugintemplate |
| *Expedition 64 inflight crew portrait* (NASA) | Source photo of the reference images in `docs/images` (README only, not shipped with the plugin) | Public domain (NASA) | https://commons.wikimedia.org/wiki/File:Expedition_64_inflight_crew_portrait_(2).jpg |

The model files are unmodified copies of the upstream releases.

Because the combined work includes Apache-2.0 components, binary
distributions are effectively covered by GPL-3.0 (GPL-2.0-or-later allows
this), which is compatible with the Apache License 2.0.

The full license texts of ONNX Runtime and DirectML are included in their
respective packages, downloaded at build time from the sources above.
