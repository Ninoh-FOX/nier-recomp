# Third-party notices

This project is licensed under GPL-3.0-or-later. It uses or includes the following third-party components.

| Component | Use | License |
|---|---|---|
| [Eden](https://git.eden-emu.dev/eden-emu/eden) | Shader recompiler (`src/shader_recompiler`, `src/common`), fetched by `tools/setup.sh` and patched with `tools/patches/` | GPL-3.0-or-later |
| [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) (via Eden) | Frame-generation integration in `runtime/src/nnsdk/nvn/lsfg/` (loads the user's own `Lossless.dll`; no Lossless Scaling code or shaders are included) | GPL-3.0-or-later |
| [AMD FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR) | Upscaling shaders (`runtime/src/nnsdk/nvn/shaders/`, compiled into `spirv.h`) | MIT, Copyright (c) 2021 Advanced Micro Devices, Inc. |
| [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools) | SPIR-V optimizer, built from the copy shipped in the Android NDK | Apache-2.0 (see `licenses/SPIRV-Tools.txt`) |
| [sirit](https://github.com/eden-emulator/sirit) | SPIR-V emitter used by the shader recompiler | BSD-3-Clause |
| [SPIRV-Headers](https://github.com/KhronosGroup/SPIRV-Headers) | SPIR-V grammar headers | MIT-style (Khronos) |
| [{fmt}](https://github.com/fmtlib/fmt) | Formatting library used by Eden's code | MIT |
| [Boost](https://www.boost.org/) (headers) | Used by Eden's shader recompiler | BSL-1.0 |
| [Mesa 26.2.8 (Turnip)](https://gitlab.freedesktop.org/mesa/mesa) | Vulkan driver `libvulkan_rp5pr.so` inside the APK, commit `36cc09f4`, modified with `tools/patches/turnip/`, built by `tools/build_turnip.sh` | Mainly MIT (texts in `licenses/mesa/`; each source file carries its own notice) |
| [libadrenotools](https://github.com/bylaws/libadrenotools) `8fae8ce` | Loads that driver | BSD-2-Clause (`licenses/libadrenotools.txt`) |
| [liblinkernsbypass](https://github.com/bylaws/liblinkernsbypass) `aa39758` | Used by libadrenotools | BSD-2-Clause (`licenses/liblinkernsbypass.txt`) |
| [Opus](https://github.com/xiph/opus) 1.6.1 | Audio decoder | BSD-3-Clause (`licenses/opus.txt`) |
| [astc-encoder](https://github.com/ARM-software/astc-encoder) 5.7.1 | ASTC decoder for the achievement icons (decompression only) | Apache-2.0 (`licenses/astc-encoder.txt`) |
| [disco-recomp](https://github.com/IamWilmar/disco-recomp) | Basis of the Opus decoder glue in `runtime/src/nnsdk/codec.cpp` | GPL-3.0-or-later |
| [catherine-recomp](https://github.com/IamWilmar/catherine-recomp) | Basis of the rumble thread in `runtime/src/loader/android_main.cpp` and `runtime/src/nnsdk/hid.cpp` | GPL-3.0-or-later |
| Eden commit `f8f85c78b0` (#4635) | Basis of `tools/patches/eden-fold-quad-derivative.patch` | GPL-3.0-or-later |
| Android NDK `native_app_glue` | NativeActivity glue | Apache-2.0 |
| Achievement descriptions | One-line texts in `runtime/src/nnsdk/logros_descripciones.cpp`: the official descriptions published on Steam for NieR:Automata (app 524220) in nine languages; the Russian and Dutch ones are this fork's own translations | Text © SQUARE ENIX CO., LTD.; quoted short descriptions, not covered by this project's license |

Lossless Scaling and its `Lossless.dll` are not distributed here; the DLL must come from the user's own purchase.

AMD FidelityFX FSR 1 license (MIT):

```
Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```
