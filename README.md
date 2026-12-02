<p align="center"><img src="docs/icon.png" width="128" alt=""></p>

# NieR:Automata port for Retroid Pocket 5 & Flip 2

**Made for the Adreno 650.** A native Android port of the console version of **NieR:Automata The End of YoRHa Edition**, built exclusively for the
**Retroid Pocket 5** and the **Retroid Pocket Flip 2** (Snapdragon 865), from **your own copy** of the game. The game's
own ARM64 code runs directly on the device's CPU, while this project reimplements the parts of the console it talks to.

> **Free, unofficial fan project.** Not affiliated with, endorsed or sponsored by the console maker or
> Square Enix, PlatinumGames. All trademarks belong to their owners. This repository contains **no game code and no game assets**. To use
> it you need a copy of the game that you bought, with its files extracted on your own console.

> ## This is a fork
> Modified version of [IamWilmar/nier-recomp](https://github.com/IamWilmar/nier-recomp) v1.5.0 (commit `29fcdc1`), by
> Ninoh-FOX, December 2026, aimed at the **Retroid Pocket 5**. All credit for the port goes to its author; please report
> problems of this build here, not there. Download: [releases of this fork](https://github.com/Ninoh-FOX/nier-recomp/releases).
>
> **What changes**
> - Lighting, shadows and tone: the game's lighting data (`rom:/Enlighten`) is found and loaded.
> - Opus sound effects (they were silent); enemy bullets are drawn filled.
> - Own Turnip driver (Mesa 26.2.8 + patch) in the APK, used on the Retroid Pocket 5. On KGSL a zero-timeout fence poll
>   waited for the GPU to finish; with the fix the factory goes from about 24-27 to 30 fps on average.
> - Render-finished semaphore per swapchain image, safer resource destruction and swapchain creation.
> - Rumble, on the device's motor (game option, or the `sin_vibracion` file).
> - Pausing with HOME really pauses; pressing Back twice closes the game.
> - **Local achievements:** the game still carries the 47 achievements of its other editions, and its own unlock calls
>   are now recorded on the device, with a card that slides in (icon and title) when you earn one. See *Achievements*.
>
> **Measured** on the previous build, v1.5.0-rp5.3 (Retroid Pocket 5, Android 13, *Easy*, factory on foot, no
> `registro`): 29.9-30.1 fps on average in ten runs, with 0.7-14.8 % of the frame intervals above 40 ms. No GPU hang
> in those ten runs. With achievements, only short samples were taken (30.0 fps, LSFG off): not enough to say whether
> the pacing changed.
>
> **Known limits**
> - Some unevenness of frame pacing, as measured above.
> - An earlier build with this driver had one recovered GPU hang whose cause is unknown; none seen since.
> - A horizontal orange streak in the flight section has not been compared with the original.
> - Frame generation (LSFG, optional, off by default) **was tested** with this driver on 2026-12-02: it works, but
>     - in menus it interpolates the menu together with the game, so moving the cursor or changing text can show
>       doubled numbers and letters and bent lines for a moment (it does not happen with LSFG off);
>     - in heavy open areas the GPU has no room for it: the guard keeps switching it off, so it stays close to 30 fps;
>     - one recovered GPU hang was seen with LSFG on (cause not identified). If you want clean text or the most
>       stability, leave it off.
> - If recreating the swapchain fails when coming back from the background, the screen can stay black.
> - Achievements: only those earned from this version on are recorded; nothing is imported from older saves. If an old
>   save already has a progress counter at its target, the achievement may be recorded when the game counts another
>   valid action and asks for the unlock again. The game files have no descriptions, only titles; one list for the
>   whole install, shared by every save slot.
> - The rumble strength was tuned on one Retroid Pocket 5: soft and strong hits may feel alike. Turning it off (game
>   option or `sin_vibracion`) has not been verified on the device.
> - Not tested on the Flip 2: there the stock driver is used unless a file `con_turnip` exists.
> - The *update notices* still look at the original project. This APK has a different signature: to change from one to
>   the other you must uninstall first. Game files and saves live in your own folder and are not removed by that, but
>   make a backup first.
>
> **Extra options:** `sin_turnip` uses the stock Qualcomm driver; `con_turnip` tries Turnip on other devices;
> `sin_vibracion` turns the rumble off. All are read at start-up.

## Status

*(From the original project.)* **Release 1.3.0 — playable.** The whole opening, the factory and the City Ruins open world run at a locked
30 fps, upscaled from the game's dynamic 720p to 1080p with AMD FSR 1, with anisotropic filtering.

- Optional frame generation to ~60 fps (see *Options*), off by default.
- Known issue: some tree leaves show dark blue/purple patches.

## Why only the Retroid Pocket 5 and Flip 2

This port was written for one chip, the **Snapdragon 865 with its Adreno 650 GPU**, and tuned to its limits instead of
trying to run everywhere:

- **Run the game, not a whole console.** Translating the full console system costs CPU, GPU and memory this chip does not
  have to spare. Here the game's own ARM64 code runs natively and only what it actually calls (files, threads, input,
  audio, graphics) is reimplemented, so almost the whole device is left for the game.
- **Built around the Adreno 650 and its stock Qualcomm Vulkan driver** (Vulkan 1.1). The graphics layer uses exactly the
  features this driver offers and works around its quirks; for example, GPU shader code that relies on features the
  Adreno 650 only has in compute shaders is rewritten so it renders correctly.
- **A 33 ms budget per frame.** The GPU usually runs at ~587 MHz, so the target is a **locked 30 fps**: the game renders
  at its handheld resolution (around 720p) and AMD FSR 1 upscales it to the 1080p screen. Where a game can get heavier
  than that budget, the internal resolution drops for a moment instead of the frame rate.
- **About 2.7 GB of free memory** out of 8 GB while a game runs. GPU caches have fixed limits so a big area never
  pushes the game out of memory, and translated shaders are stored on the device so each one is only built once.
- **Eight cores, used deliberately.** The game's threads are kept on the four big Cortex-A77 cores, the fast ones.
- **Optional frame generation** to show ~60 fps, only when the GPU has room left after the real 30.

Developed and tested on the **Retroid Pocket Flip 2** (Android 13). The **Retroid Pocket 5** has the same chip, memory and
driver, so it should behave the same. Other Snapdragon 865 / Adreno 650 devices might work but are untested; devices
with other GPUs (other Adreno generations, Mali, PowerVR…) are not supported.

## What you need

- **The game files of version 1.0.2**, already extracted on your own console, as plain folders:
  - **ExeFS** — the folder with `main`, `main.npdm`, `sdk`, … of the game *with update 1.0.2 applied*
    (the app checks the build ID of `main`: `992787e2b54259948b844059a8ab21ad619d44de`).
  - **RomFS** — the game's RomFS with the same update applied.

- Enough free space for the game plus about 1 GB for the shader cache and saves (internal storage or SD card).

**Where do the files come from?** From your own copy of the game: if your console runs custom firmware, its homebrew
tools can extract the ExeFS and RomFS for you. The app only reads those plain folders (it doesn't open packaged or
protected files), which keeps it simple, and it will tell you exactly what is missing if a folder isn't usable. Questions
about the app itself are always welcome in the issues; just please don't share or ask for game files there.

## Install and first run

1. Download `nierport-vX.Y.Z.apk` from the [latest release](https://github.com/Ninoh-FOX/nier-recomp/releases/latest) (or build
   it yourself, below) and install it on the device.
2. Copy your extracted game folders to the device, anywhere you like (for example one folder `NieR` with the ExeFS
   and RomFS folders inside).
3. Open the app, grant *All files access*, browse to that folder with the touch screen or the d-pad and choose
   **Use this folder**. The app checks that the files are this game, the right version and not encrypted.
4. Press **Start game**. From then on the app starts the game directly; to choose another folder, switch on
   *Change folder* in the settings panel (see below) or open the app twice in a row (within ten seconds).

Saves, the shader cache and `log.txt` are written into that same folder. The first time you visit each place the game
may stutter while its shaders are translated and compiled; they are cached for the next time.

## Controls and the settings panel

- **The face buttons follow the device's controller mode.** In both of the Retroid's modes (Xbox and Retro) every button
  does what the button in that same place does on the game's original console: B at the bottom, A on the right, X on top,
  Y on the left. You can change the mode from the quick settings while the game is running. Any other controller, over
  USB or Bluetooth (a DualSense, for example), is read by position too: its bottom button is B.
- **Settings panel.** Swipe in from the right edge of the screen (the system's back gesture, the one that shows an arrow)
  and a panel slides out over the game. It has a switch for the FPS counter (your choice is remembered) and *Change
  folder*, which brings the folder screen back the next time you open the app. The same swipe, a tap outside the panel
  or a few seconds without touching it hide it again.
- **Achievements.** With the pause menu open, an **ACHIEVEMENTS** button appears under the *SYSTEM* tab (touch only, so
  it does not get in the way of the controls). It opens the list of the 47 achievements, with the game's own icons and
  titles in the language chosen in the game's settings and the date of the ones you have; locked ones show `????` (tap
  one to see its title, which may spoil the story). It looks like the game's own menus: move the highlighted row with the
  D-pad or by tapping it, press A (or tap the highlighted row) to show a locked title, scroll with your finger; B, Back or
  the on-screen *BACK* button close it, and the game does not see those presses. It plays the game's own menu sounds
  (cursor, confirm, cancel). Earned achievements are kept in `logros.bin` in the
  game folder (back it up together with your saves).
- **Save report** (settings panel): writes a folder `reports/<date>/` into the game folder with the log, a screenshot of
  the moment you opened the panel, the frame times of the last seconds and basic device information (model, Android
  version, memory). Nothing is sent anywhere. To report a problem, open an
  [issue](https://github.com/Ninoh-FOX/nier-recomp/issues) and attach those files (look at them first: the log contains the
  names of your folders).
- **Update notices** (settings panel, on by default): about eight seconds after the game starts, the app asks GitHub's
  public API which release is the latest (a single request, without an account; nothing about you or your game is sent).
  If there is a newer one, a banner says so and *Get vX.Y.Z* opens its page; install that APK over this one. Switch it
  off and the app makes no network request at all.

## Options

Creating an empty file (or folder) with one of these names in the game folder changes how the port runs. Most are read
at start-up.

| Name | Effect |
|---|---|
| `lsfg/` | Frame generation (Lossless Scaling's LSFG) to show ~60 fps. Needs **your own** `Lossless.dll` from the Windows app *Lossless Scaling* (sold on Steam), copied into that `lsfg` folder or to `Download/Lossless.dll`. Not included here. Tested: menus can show doubled text while the cursor moves (see *Known limits*). |
| `sin_fps` | Hides the FPS counter (the same switch as in the settings panel). |
| `sin_avisos_version` | Turns the update notices off: no request to GitHub (the same switch as in the settings panel). |
| `con_barras_sistema` | Keeps Android's navigation and status bars on screen. By default the app hides them while the game runs (swipe in from an edge to bring them up for a moment). Read when the game window gets focus. |
| `botones_xbox`, `botones_retro` | Force the face buttons to be read by position (`botones_xbox`) or by name (`botones_retro`) if a controller comes out swapped. |
| `registro` | Verbose log (line by line) plus a watchdog that prints the game's stack if it hangs. Slower: for debugging. |

## How it works

```
APK
├── SetupActivity (Java)   finds and checks the user's game files, then starts the native activity
└── NativeActivity
    ├── loader             maps main + subsdk* from the ExeFS, applies relocations, links imports,
    │                      patches the few instructions that cannot run on Android (svc, tpidrro_el0, counters)
    └── libnnsdk.so        reimplementation of the console SDK the game imports: nn::os (threads, sync, memory),
        │                  nn::fs (RomFS, saves), nn::hid (controller), audio (AAudio), codecs, …
        └── nvn/           the NVN graphics API on top of Vulkan; the game's Maxwell shaders are translated to
                           SPIR-V with Eden's shader recompiler, then cached
```

The SDK and NVN layers were written from scratch by observing what the game calls and with which values (there are no
official SDK headers or code in this repository); comments next to each deduced value give the evidence. Code comments
are mostly in Spanish.

## Building

Requirements (Linux): Android SDK with **NDK 29.0.14206865**, build-tools 36.0.0 and platform android-36; a JDK
(17 or newer); CMake ≥ 3.22; Python 3 (with mako, packaging and yaml); meson, ninja, bison, flex, git, curl and zip.

```bash
tools/setup.sh       # once: fetches the pinned third-party sources (Eden's shader recompiler, sirit, fmt, Boost…)
tools/build_turnip.sh  # once: downloads, patches and builds the Turnip driver
tools/build_apk.sh   # builds build/nierport.apk
adb install -r build/nierport.apk
```

`ANDROID_HOME` selects the SDK (default `~/Library/Android/sdk`). The APK is signed with the Android debug key unless you
pass `KEYSTORE=… KS_PASS=…`. For development, `tools/apk.sh` builds, installs, starts the game on the device connected by
adb and prints its log. The Python scripts in `tools/` are analysis helpers that work on your own extracted files in
`work/` (ignored by git).

## Support

Everything here is free and stays free: every build is public and the same for everyone, and donations do not unlock
anything. If this port saved you a weekend and you want to say thanks, you can buy me a coffee at
[ko-fi.com/iamwilmar](https://ko-fi.com/iamwilmar). It helps me keep working on these ports. Thank you!

## License

GPL-3.0-or-later (see [LICENSE](LICENSE)), because it builds on Eden's shader recompiler (GPL-3.0-or-later). Third-party
components and their licenses are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

---

## En español

**Esto es un fork** de IamWilmar/nier-recomp v1.5.0 para la Retroid Pocket 5: luces, sombras y tono corregidos, efectos
de sonido Opus, balas rellenas, vibración, driver Turnip propio (~30 fps de media en la fábrica, en Fácil, con un 0,7-14,8 % de
fotogramas de más de 40 ms), HOME pausa de verdad y Atrás dos veces cierra. **Logros locales:** el juego conserva los 47
logros de sus otras versiones y ahora se registran en el aparato, con un aviso que baja con su icono y su título; con el
menú de pausa abierto, el botón táctil **LOGROS** bajo la pestaña *SISTEMA* abre la lista, con el aspecto y los sonidos
de los menús del juego (títulos en el idioma elegido en los ajustes del juego; la cruceta o un toque eligen la fila, A
enseña el título de uno bloqueado; B, Atrás o *ATRÁS* la cierran). Se guardan en `logros.bin` en la carpeta del juego; solo cuentan los
conseguidos desde esta versión y el juego no trae descripciones, solo títulos. La firma es distinta de la del original: hay
que desinstalar antes de cambiar de una APK a otra (copia tus partidas antes). `sin_turnip` usa el driver de serie. Los
límites conocidos están en la nota del principio.

Port nativo para Android de la versión de consola de **NieR:Automata The End of YoRHa Edition**. El código ARM64 del juego corre directo en la
CPU y este proyecto reimplementa el SDK de la consola y la API gráfica NVN sobre Vulkan.

- **Necesitas tu propia copia del juego**, versión 1.0.2, con el ExeFS y la RomFS ya extraídos en tu consola, como
  carpetas normales. Salen de tu propia copia: si tu consola tiene firmware modificado, sus herramientas homebrew los
  extraen. La app solo lee esas carpetas y te dice qué falta si algo no está. Este repositorio no tiene código ni
  archivos del juego.
- Descarga la APK de [Releases](https://github.com/Ninoh-FOX/nier-recomp/releases/latest) e instálala. Copia esas carpetas al
  dispositivo, abre la app, dale el permiso de archivos, elige la carpeta y pulsa *Iniciar juego*.
  Las partidas y la caché de shaders se guardan en esa misma carpeta.
- Hecho exclusivamente para la Retroid Pocket 5 y la Retroid Pocket Flip 2 (Snapdragon 865, Adreno 650): todo está
  ajustado a ese chip y a sus límites (30 fps fijos con presupuesto de 33 ms por frame, ~2,7 GB de memoria libre, núcleos
  grandes para el juego). Probado en la Flip 2.
- Los botones quedan donde están en la consola original del juego en los dos modos del mando de la Retroid (Xbox y
  Retro), y cualquier otro mando, por USB o Bluetooth, se lee por posición. Deslizando un dedo desde el borde derecho de
  la pantalla sale un panel de ajustes, con el interruptor del contador de FPS y el de volver a elegir la
  carpeta. Con la carpeta ya elegida, la app abre el juego directamente.
- En ese panel también está *Guardar reporte*: el log, una captura del momento en que abriste el panel e información del
  aparato van a `reports/` dentro de la carpeta del juego, sin enviarse a ningún sitio; para avisar de un fallo, abre un
  [issue](https://github.com/Ninoh-FOX/nier-recomp/issues) y adjúntalos. Y los *avisos de versión* (encendidos de serie): al
  abrir el juego, la app pregunta a la API pública de GitHub cuál es la última release (una sola petición, sin cuenta ni
  datos tuyos) y, si hay una más nueva, lo avisa y *Descargar* abre su página. Apagados, la app no usa la red.
- Proyecto de fans, gratis (las donaciones son opcionales y no desbloquean nada), sin relación con el fabricante de la consola ni
  con Square Enix, PlatinumGames.
- Si quieres apoyar el trabajo: [ko-fi.com/iamwilmar](https://ko-fi.com/iamwilmar). Es opcional y no desbloquea nada: todas las versiones son gratis e iguales para todos.
