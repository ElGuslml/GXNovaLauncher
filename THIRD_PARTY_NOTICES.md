# Third-party notices

Files in this repository from other projects:

- **Oswald** (`fonts/Oswald-*.ttf`, embedded in each launcher's executable: the titles): https://github.com/googlefonts/OswaldFont,
  Copyright 2016 The Oswald Project Authors, SIL Open Font License 1.1 (`fonts/OFL-Oswald.txt`). Static instances
  (weights 500, 600, 700) of Google Fonts' variable font, made with fontTools' instancer.
- **Source Sans 3** (`fonts/SourceSans3-*.ttf`, embedded likewise: the text): https://github.com/adobe-fonts/source-sans,
  Copyright 2010-2020 Adobe, with Reserved Font Name 'Source', SIL Open Font License 1.1 (`fonts/OFL-SourceSans3.txt`).
  Adobe's own TTF files of release 3.052R (weights 400, 500, 600, 700), unmodified (`SourceSans3-Semibold.ttf` saved
  as `SourceSans3-SemiBold.ttf`).
- **Unbounded**, **Manrope** and **JetBrains Mono** (`fonts/Unbounded-*.ttf`, `Manrope-*.ttf`, `JetBrainsMono-*.ttf`,
  embedded in each launcher): https://github.com/googlefonts/unbounded, Copyright 2022 The Unbounded Project
  Authors; https://github.com/googlefonts/manrope, Copyright 2018 The Manrope Project Authors;
  https://github.com/JetBrains/JetBrainsMono, Copyright 2020 The JetBrains Mono Project Authors. SIL Open Font License
  1.1 (`fonts/OFL-Unbounded.txt`, `OFL-Manrope.txt`, `OFL-JetBrainsMono.txt`). Static instances of Google Fonts'
  variable fonts, made with fontTools' instancer.
- **nanosvg** (`thirdparty/nanosvg/`): https://github.com/memononen/nanosvg, Copyright (c) 2013-14 Mikko Mononen,
  zlib license (`thirdparty/nanosvg/LICENSE.txt`). It draws the launcher's icons and art.
- **stb_image_write** (`thirdparty/stb/stb_image_write.h`, v1.16): https://github.com/nothings/stb, Copyright (c) 2017
  Sean Barrett, MIT license or public domain (the file's end). Only its deflate compressor is used: the archives of
  characters imported from other games (`character_import.cpp`).
- **stb_vorbis** (`thirdparty/stb/stb_vorbis.c`, v1.25): https://github.com/nothings/stb, Copyright (c) 2017 Sean
  Barrett, public domain or MIT (the license at the file's end). It decodes the player's
  own songs (`vorbis.cpp`).
- **dr_libs** (`thirdparty/dr_libs/`: dr_mp3 and dr_wav): https://github.com/mackron/dr_libs, David Reid, public domain
  or MIT No Attribution (the license at each file's end). They decode the player's own songs (`audio_file.cpp`).
- **libopus** 1.5.2's decoder (`thirdparty/opus/`): https://opus-codec.org, Copyright 2001-2023 Xiph.Org, Skype Limited,
  Octasic, Jean-Marc Valin, Timothy B. Terriberry, CSIRO, Gregory Maxwell, Mark Borgerding, Erik de Castro Lopo, Mozilla,
  Amazon, BSD 3-Clause (`thirdparty/opus/COPYING`). It decodes the player's own songs. A game that ships the launcher
  includes its notice.
- **meshoptimizer** (`thirdparty/meshoptimizer/`, version 1.3's simplifier): https://github.com/zeux/meshoptimizer,
  Copyright (c) 2016-2026 Arseny Kapoulkine, MIT license (`thirdparty/meshoptimizer/LICENSE.md`). It simplifies
  imported custom characters (`wtde_skin.cpp`). A game that ships the launcher includes its notice.
- **The CMU Pronouncing Dictionary** (`modules/guitar_hero/lip_words.bin`, packed by GHWoRRecomp's tools):
  https://github.com/cmusphinx/cmudict, Copyright (C) 1993-2015 Carnegie Mellon University, BSD 2-Clause
  (`modules/guitar_hero/lip_words.LICENSE.txt`). The sounds of the player's own songs' lyrics (`lip_sync.cpp`). A game that ships
  the launcher includes its notice.
- **ONNX Runtime 1.24.4 C API and float16 headers** (`thirdparty/onnxruntime/`), Copyright (c) Microsoft Corporation,
  MIT. The launcher uses them to run the optional drum AI. [License](thirdparty/onnxruntime/LICENSE)
  · [Microsoft's NuGet package](https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime.DirectML/1.24.4).

The launcher is also built with SDL 3 (zlib), Dear ImGui (MIT), toml++ (MIT) and stb (MIT or public domain), taken
from the ReXGlue SDK's tree; their notices are the SDK's.
