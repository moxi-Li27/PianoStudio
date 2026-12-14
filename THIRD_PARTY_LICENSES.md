# Third-Party Software & Licenses

PianoStudio itself is licensed under the **MIT License** (see `LICENSE`).
This distribution uses or dynamically links the following third-party open-source components:

## 1. Dynamically Linked LGPL Libraries (Replaceable DLLs)

- **Qt 6** (`Qt6Core.dll`, `Qt6Gui.dll`, `Qt6Widgets.dll`, `Qt6OpenGL.dll`, `Qt6OpenGLWidgets.dll`, `Qt6Svg.dll`)
  - License: **GNU Lesser General Public License v3 (LGPLv3)**
  - Source: https://www.qt.io/
  - Integration: Dynamically linked via public Qt 6 DLLs only (zero Qt private modules). Users may replace the Qt 6 DLLs with compatible builds.

- **SoundTouch Audio Processing Library (v2.3.3)** (`SoundTouch.dll`)
  - Copyright (c) Olli Parviainen
  - License: **GNU Lesser General Public License v2.1 (LGPLv2.1)**
  - Source: https://codeberg.org/soundtouch/soundtouch (https://www.surina.net/soundtouch/)
  - Integration: Strictly dynamically linked as a standalone shared library (`SoundTouch.dll`) through its public C ABI (`SoundTouchDLL.h`). In full compliance with LGPLv2.1, users may modify SoundTouch and drop a compatible `SoundTouch.dll` next to `PianoStudio.exe`.

## 2. Permissively Licensed Libraries (MIT / Public Domain / OFL)

- **CLAP (CLever Audio Plugin) C Headers (v1.2.2)** (`third_party/clap/`)
  - License: **MIT License**
  - Source: https://github.com/free-audio/clap

- **miniz (v3.0.2)** (`third_party/miniz/`)
  - License: **MIT License**
  - Source: https://github.com/richgel999/miniz

- **dr_wav / dr_flac / dr_mp3** (`third_party/audio_decoders/`)
  - Author: David Reid
  - License: **MIT-0 / Public Domain**
  - Source: https://github.com/mackron/dr_libs

- **stb_vorbis** (`third_party/audio_decoders/stb_vorbis.c`)
  - Author: Sean Barrett
  - License: **MIT / Public Domain**
  - Source: https://github.com/nothings/stb

- **Bravura Music Font** (`resources/fonts/Bravura.otf`)
  - Author: Steinberg Media Technologies GmbH
  - License: **SIL Open Font License 1.1 (OFL-1.1)**
  - Source: https://github.com/steinbergmedia/bravura
