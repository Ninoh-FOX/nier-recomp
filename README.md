<p align="center"><img src="docs/icon.png" width="128" alt=""></p>

# NieR:Automata port for Retroid Pocket 5 & Flip 2

**Made for the Adreno 650.** A native Android port of the console version of **NieR:Automata The End of YoRHa Edition**, built exclusively for the
**Retroid Pocket 5** and the **Retroid Pocket Flip 2** (Snapdragon 865), from **your own copy** of the game. The game's
own ARM64 code runs directly on the device's CPU, while this project reimplements the parts of the console it talks to.

> **Free, unofficial fan project.** Not affiliated with, endorsed or sponsored by the console maker or
> Square Enix, PlatinumGames. All trademarks belong to their owners. This repository contains **no game code and no game assets** (the only game text in it are the short achievement descriptions quoted from Steam, credited in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). To use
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
>   are now recorded on the device, with a card that slides in (icon and title) when you earn one. The list shows each
>   one's description in the 11 languages of the game. See *Achievements*.
>   Since 1.6.0-rp5 it follows the language chosen in the game's settings in all 11 (the game numbers its languages in
>   another order than its menu, and before that several showed another language), and the screen copies the look of
>   the game's own menus, measured on the device: the background with its shading towards the edges and its line
>   drawing (still, where the game slowly slides it), rows that let the background show through, the selected row's
>   shadow, the title's shadow and the help bar with the game's own button legend (*Select / Confirm / Back*, read from
>   the game files).
> - **The free DLC, enabled by default:** the Switch add-on *6C2P4A118680823* (2P/9P/P2 body replicas, YoRHa uniforms,
>   the Mama and Carrier Pod skins, fox masks and two hair ornaments) is only an unlock flag; its items are already in
>   the game files. The port now reports it as installed and serves that flag, so they appear in *Key items* without
>   copying anything. It can be switched off in the settings panel or with the `sin_dlc` file (applies at the next start).
> - **1.7.5-rp5:** a GPU hang no longer has to close the game. When a batch of GPU work ran for more than two seconds,
>   the kernel driver discarded the game's whole GPU context; Turnip reported the device as lost and the game closed.
>   In other cases the kernel skipped the bad batch and could answer the next one with an error although it had been
>   queued, and Turnip treated that as a loss too. The driver (26.2.8-rp5-v4) now creates a new context and carries on, and the port
>   uploads again the textures that were on their way. What you notice is a stall of about two seconds. **The hangs
>   themselves are not fixed**, see *Known limits*.
> - **1.7.4-rp5:** fixes the game turning choppy for good after a long session (reported after about four hours,
>   on leaving the pause menu): the stutter came in 1-2 s cycles in the game, not in the menu. Two causes:
>   - **Texture images piled up.** NieR almost never finalizes its textures: it abandons the texture objects and
>     creates new ones over the same memory. On the Switch that costs nothing (the texels are that memory); in the
>     port every texture also had its own Vulkan image, kept forever. In the reporting session, 12,362 of 12,500
>     images created were still alive (about 3 GB); when allocations started failing, 13,088 were. Now, when the game creates a
>     texture over memory that older ones were using, their images are released (not those whose content was drawn by
>     the GPU: render targets, copy destinations, compute images). If the game uses one again, it is rebuilt from its
>     memory, as on the Switch.
>   - **Running out of memory stalled the frame.** A texture that could not get memory was retried every second,
>     forever, and every try waited up to 160 ms for Android to free RAM, on the thread that submits the frame.
>     Retries are now spaced out (about 1, 2, 4, 8 s, then every 10 s), only the first try of a texture may wait,
>     for two seconds after an allocation failure the allocator skips its explicit waits, empty blocks are given back, textures go to the tightest free gap, and a texture
>     is retried early when enough memory has been freed.
>
>   With memory exhaustion forced on purpose (a test-only build), v1.7.3 dropped to 15.8-16.7 fps with 633 ms
>   stalls, the same symptom; this version stayed at 30 fps, and the map and minimap came back on their own once
>   memory was available again (one 267 ms stall remained in that test). In alternating runs without forcing anything,
>   1.7.4 and 1.7.3 performed the same (29.8-30.3 fps, worst frame 117 ms). This reduces texture memory accumulation
>   and mitigates the recurring stutter under memory pressure; it does not claim that every leak is gone, and a full
>   four-hour session has not been repeated yet.
>   During the tests one GPU hang closed the game (a test build, kernel status 00E79087, the same signature as the
>   rare hangs listed under *Known limits*); none in the final runs. Released by the maintainer's decision.
> - **1.7.3-rp5:** fixes money (G) and EXP figures shown blank in shops, in the final price of unique items and in
>   quest rewards. The game writes those numbers as UTF-8 and converts them to UTF-16 with two Nintendo SDK functions
>   that the port only stubbed (they reported success without writing, so the game ended the text at length 0). The
>   four missing `nn::util` UTF-8/UTF-16 conversion and length functions are now implemented. Shop prices show again
>   on the RP5; the other affected figures, quest rewards included, are still to be checked on screen.
> - **1.7.2-rp5:** the sun's lens flare can now go out when the sun is hidden behind geometry. The port runs a real
>   Vulkan occlusion query for the game's light probes (a 4-vertex strip drawn with depth test and no colour writes,
>   between a counter reset and its report) and writes the measured samples back to the game when the GPU finishes;
>   the other samples reports stay synthetic. In the desert test the flare went out when the sun was behind the rocks:
>   sun in view 36,964-53,846 samples (flare on), behind the rocks 41-656 (flare off). The `sin_oclusion` file turns the
>   real measurement off live and restores the synthetic report.
> - **1.7.1-rp5:** the periodic flicker of the sun's rainbow lens flare (verified in front of the Goliath arm in the
>   factory) is gone. The game resets the occlusion counter before each samples report seen, and the port ignored it:
>   the counter kept growing and the game hid the flare about 4 frames out of 8 (consistent with its low half turning
>   negative every ~4 frames). The reports are still synthetic (everything counts as visible).
> - **1.7.0-rp5:** fixes a world that, after loading a save, could stay dark until the app was restarted (copies of
>   GPU-written data outlived the memory the game freed and reloaded; the port now drops the copies that overlap a
>   memory pool when the game creates or frees it); a full review of the code (the swapchain is recreated again if that
>   fails, the audio stream is reopened if it cannot start, short or interrupted file reads and writes are completed,
>   `logros.bin`, crash handling, module loading; unused code was removed); the settings panel and the first-run
>   screen follow the Android language (Spanish or English), and options that apply on the next start say *NEEDS
>   RESTART*. *LSFG 60 FPS* says so too, although with the DLL present when the game starts it applies live. **New package name** `io.github.ninohfox.nierport`: it installs as a separate app (see
>   *Known limits*).
> - **Update notices from this fork:** the version check and *Get vX.Y.Z* now look at this fork's releases, and the APK
>   reports its full version (`1.7.5-rp5`), so a newer build of the fork is noticed.
>
> **Measured** on the previous build, v1.5.0-rp5.3 (Retroid Pocket 5, Android 13, *Easy*, factory on foot, no
> `registro`): 29.9-30.1 fps on average in ten runs, with 0.7-14.8 % of the frame intervals above 40 ms. No GPU hang
> in those ten runs. With achievements, only short samples were taken (30.0 fps, LSFG off): not enough to say whether
> the pacing changed.
>
> **Known limits**
> - Some unevenness of frame pacing, as measured above.
> - Rare GPU hangs. Their cause is still open. Up to 1.7.4 about half of the logged ones closed the game (7 of 14); since
>   1.7.5 the game is meant to stall for a moment and go on. In the final tests of 1.7.5 there was one in about an hour of play, of the
>   kind that used to close the game, and it went on at 30 fps. Two limits: at the fourth such fault within a minute, or after 16 in
>   a session, the driver gives up and the game closes; and something the GPU had drawn only once, right at that moment,
>   may be left damaged until the game draws it again (not seen in the tests).
> - Earlier notes on those hangs (the kernel reports "GPU hang", the game keeps running after a brief stall): seen
>   with 1.6.0 and during the development of 1.7.0 (about three in four hours of repeated loading in the desert camp).
>   Their cause is still open and being investigated. **1.7.2-rp5 is released with two of them in its final test
>   batch.** The batch lasted about 75 minutes in all, including the tests of both versions. The kernel logged two
>   recovered hangs with 1.7.2, one during the series of loads and one in an 8-minute run; none in the two runs of
>   1.7.1 nor in four later runs of 1.7.2. Similar hangs had been seen before. Whether the occlusion change played a
>   part is still undetermined. Released by the maintainer's decision.
> - Pacing of 1.7.2 (frame presentation intervals above 40 ms in the sampled windows, 16 windows of ~108 per 8-minute
>   run): 270 and 212 against 148 and 164 for 1.7.1 in the final batch; a later A/B of the same APK with the real
>   occlusion and with synthetic reports (`sin_oclusion`) did not reproduce the pacing regression (142 and 179 with
>   it, 180 and 193 without). About 30 fps on average in every run.
> - Real occlusion (1.7.2) was checked against rocks in the desert; the Goliath arm with the camera moving, and the
>   cloudy City Ruins (where the game does not send the sun probe), were not re-tested.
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
>   valid action and asks for the unlock again. One list for the whole install, shared by every save slot. The game files
>   have no descriptions: they come with the port, taken from the official Steam texts (Japanese, English, French,
>   Italian, German, Spanish, Korean, Simplified and Traditional Chinese); Russian and Dutch, which Steam does not have,
>   are the port's own translations. Checked on a Retroid Pocket 5 in Spanish only. A description that does not fit in one
>   line is drawn with a smaller font, down to a minimum (the longest Spanish one fitted at full size on the RP5).
> - The rumble strength was tuned on one Retroid Pocket 5: soft and strong hits may feel alike. Turning it off (game
>   option or `sin_vibracion`) has not been verified on the device.
> - Not tested on the Flip 2: there the stock driver is used unless a file `con_turnip` exists.
> - Since 1.7.0-rp5 the package is `io.github.ninohfox.nierport`, so it installs **next to** 1.6.0 and earlier
>   (and next to the original project's app) instead of updating them: choose the game folder and grant *All files
>   access* again, do not run both at once, and uninstall the old one when the new one works. Saves and `logros.bin`
>   stay in your game folder and are kept when you choose that same folder.
>
> **Extra options:** `sin_turnip` uses the stock Qualcomm driver; `con_turnip` tries Turnip on other devices;
> `sin_vibracion` turns the rumble off. All are read at start-up.

## Screenshots

Taken on a Retroid Pocket 5 with 1.7.2-rp5 (frame counter at the top left).

| | |
|---|---|
| ![Desert camp](docs/capturas/campamento.jpg) | ![Desert camp, tents](docs/capturas/desierto.jpg) |
| ![Pause menu with the ACHIEVEMENTS button](docs/capturas/menu.jpg) | ![Achievements list](docs/capturas/logros.jpg) |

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
  and a panel slides out over the game. It has a switch for the FPS counter (your choice is remembered), *Change
  folder*, which brings the folder screen back the next time you open the app, *Free DLC* (on by default; the
  change applies the next time you open the app; it is the `sin_dlc` file) and *LSFG 60 FPS* (greyed out, with
  *LOSSLESS.DLL MISSING*, until `Lossless.dll` is found; frame generation, read live about once a second; if the DLL was not there when the game started, restart it;
  it creates or removes `sin_lsfg` and never touches the DLL). The same swipe, a tap outside the panel
  or a few seconds without touching it hide it again.
- **Achievements.** With the pause menu open, an **ACHIEVEMENTS** button appears under the *SYSTEM* tab (touch only, so
  it does not get in the way of the controls). It opens the list of the 47 achievements, with the game's own icons and
  titles in the language chosen in the game's settings, a one-line description of what earns each one, and the date of
  the ones you have; locked ones show `????` (tap one to see its title, which may spoil the story; its description
  shows `???????` until you earn it). It
  looks like the game's own menus: move the highlighted row with the D-pad or by tapping it, press A (or tap the
  highlighted row) to show or hide a locked one, scroll with your finger; B, Back or
  the on-screen *BACK* button close it, and the game does not see those presses. It plays the game's own menu sounds
  (cursor, confirm, cancel). Earned achievements are kept in `logros.bin` in the
  game folder (back it up together with your saves).
- **Save report** (settings panel): writes a folder `reports/<date>/` into the game folder with the log, a screenshot of
  the moment you opened the panel, the frame times of the last seconds and basic device information (model, Android
  version, memory). Nothing is sent anywhere. To report a problem, open an
  [issue](https://github.com/Ninoh-FOX/nier-recomp/issues) and attach those files (look at them first: the log contains the
  names of your folders).
- **Update notices** (settings panel, on by default): about eight seconds after the game starts, the app asks GitHub's
  public API which release of [this fork](https://github.com/Ninoh-FOX/nier-recomp/releases) is the latest (a single
  request, without an account; nothing about you or your game is sent). If there is a newer one, a banner says so and *Get vX.Y.Z* opens its page; install that APK over this one. Switch it
  off and the app makes no network request at all.

## Options

Creating an empty file (or folder) with one of these names in the game folder changes how the port runs. Most are read
at start-up.

| Name | Effect |
|---|---|
| `lsfg/` | Frame generation (Lossless Scaling's LSFG) to show ~60 fps. Needs **your own** `Lossless.dll` from the Windows app *Lossless Scaling* (sold on Steam), copied into that `lsfg` folder or to `Download/Lossless.dll`. Not included here. Tested: menus can show doubled text while the cursor moves (see *Known limits*). |
| `sin_lsfg` | Turns frame generation off even if `lsfg` exists (the *LSFG 60 FPS* switch in the settings panel; read live, about once a second). |
| `sin_fps` | Hides the FPS counter (the same switch as in the settings panel). |
| `sin_avisos_version` | Turns the update notices off: no request to GitHub (the same switch as in the settings panel). |
| `con_barras_sistema` | Keeps Android's navigation and status bars on screen. By default the app hides them while the game runs (swipe in from an edge to bring them up for a moment). Read when the game window gets focus. |
| `botones_xbox`, `botones_retro` | Force the face buttons to be read by position (`botones_xbox`) or by name (`botones_retro`) if a controller comes out swapped. |
| `sin_dlc` | Do not report the free DLC (6C2P4A118680823) as installed: its key items stay out of the game (the same switch as *Free DLC* in the settings panel). By default the port writes the DLC's flag file, generated by `tools/dlc_cpk.py` (6 KB), to `aoc_port/1/` in the game folder; if you put your own extracted add-on in `aoc/1/` (or point `rutas.txt` at it with `aoc 1=`), that one is used instead; that folder must hold `data500.cpk` at its root. Read at start-up. |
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
conseguidos desde esta versión. Desde la 1.7.0 el paquete es otro (`io.github.ninohfox.nierport`) y se instala junto a la app
anterior: ver *Novedades de v1.7.0-rp5*. `sin_turnip` usa el driver de serie. Los límites conocidos están en la nota del
principio.

Capturas (Retroid Pocket 5, 1.7.2-rp5): ver *Screenshots* más arriba.

### Novedades de v1.7.5-rp5

- **Un cuelgue de la GPU ya no tiene por qué cerrar el juego.** Cuando un envío a la GPU pasaba de dos segundos, el
  kernel anulaba el contexto de GPU entero del juego; Turnip daba el dispositivo por perdido y el juego se cerraba en
  mitad de la partida. En otros casos el kernel se saltaba el envío malo y podía responder al siguiente con un error, aunque
  lo había aceptado, y Turnip también lo tomaba por una pérdida. Ahora el driver (26.2.8-rp5-v4) crea un contexto nuevo
  y sigue, y el port vuelve a subir las texturas que estaban en camino. Lo que se nota es un parón de unos dos segundos.
- **Los cuelgues en sí no están corregidos**: su causa sigue abierta. De los 14 registrados antes, 7 cerraron el juego.
  En cerca de una hora de prueba con esta versión hubo uno, de los que lo cerraban, y el juego siguió a 30 fps con la imagen
  correcta.
- Con 12 cuelgues provocados a propósito (una APK solo de prueba) quieto, andando, girando, en pausa, al salir con HOME
  y cargando la partida, el juego sobrevivió a todos y volvió a 30 fps. Con el driver sin la corrección, el primero lo
  cerraba.
- Límites: al cuarto fallo de este tipo en un minuto, o tras 16 en una sesión, el driver se rinde y el juego se cierra; y algo que la
  GPU hubiera dibujado una sola vez justo en ese momento podría quedar dañado hasta que el juego lo vuelva a dibujar (no
  se ha visto en las pruebas).
- El rendimiento es el mismo: en pasadas alternas, 29,7-30,1 fps frente a 29,9-30,0 de la 1.7.4.

### Novedades de v1.7.4-rp5

- **Corrige la ralentización permanente tras una sesión larga** (vista hacia las cuatro horas, al salir del menú de
  pausa): el juego, no el menú, iba a tirones en ciclos de 1-2 s. Había dos causas:
  - **Se acumulaban las imágenes de las texturas.** NieR casi nunca finaliza sus texturas: abandona los objetos y crea
    otros nuevos sobre la misma memoria. En la Switch eso no cuesta nada (los texels son esa memoria); en el port cada
    textura tenía además su propia imagen de Vulkan, que no se liberaba nunca. En la sesión del aviso seguían vivas
    12.362 de las 12.500 imágenes creadas (unos 3 GB); al empezar los fallos de reserva, 13.088. Ahora, cuando el juego crea una
    textura sobre memoria que usaban otras anteriores, se liberan sus imágenes (no las que tienen contenido dibujado por
    la GPU: render targets, destinos de copia, imágenes de compute). Si el juego vuelve a usar alguna, se reconstruye
    desde su memoria, como en la Switch.
  - **Quedarse sin memoria frenaba el fotograma.** Una textura sin memoria se reintentaba cada segundo, para siempre, y
    cada intento esperaba hasta 160 ms a que Android liberara RAM, en el hilo que envía el fotograma. Ahora los
    reintentos se espacian (aproximadamente 1, 2, 4 y 8 s, y luego cada 10 s), solo el primer intento de cada textura
    puede esperar, durante los dos segundos posteriores a un fallo de reserva el asignador omite sus esperas, se devuelven los bloques vacíos, cada textura va al hueco libre más ajustado
    y se reintenta antes si se ha liberado bastante memoria.
- Con la falta de memoria forzada a propósito (una APK solo de prueba), la v1.7.3 bajaba a 15,8-16,7 fps con parones de
  633 ms, el mismo síntoma; esta versión se mantuvo a 30 fps, y el mapa y el minimapa volvieron solos al haber memoria
  otra vez (en esa prueba quedó un parón de 267 ms). En pasadas alternas sin forzar nada, la 1.7.4 y la 1.7.3 rindieron
  igual (29,8-30,3 fps, peor fotograma 117 ms). Reduce la acumulación de memoria de texturas y mitiga los tirones
  recurrentes al agotarse la memoria; no garantiza que no quede ninguna fuga, y aún no se ha repetido una sesión
  completa de cuatro horas.
- Durante las pruebas un cuelgue de GPU cerró el juego (con una APK de prueba; estado del kernel 00E79087, la misma
  firma que los cuelgues raros de la nota del principio); ninguno en las pasadas finales. Se publica por decisión del
  autor del fork.

### Novedades de v1.7.3-rp5

- **Corrige las cifras de dinero (G) y EXP que salían vacías** en las tiendas, en el precio final de los objetos
  únicos y en las recompensas de misión. El juego escribe esos números en UTF-8 y los pasa a UTF-16 con dos
  funciones del SDK de Nintendo que el port solo simulaba (devolvían éxito sin escribir nada, y el juego cortaba el
  texto con longitud 0).
  Ahora están implementadas las cuatro funciones de conversión y de cálculo de longitud UTF-8/UTF-16 de `nn::util` que
  faltaban.
- Probado en una Retroid Pocket 5: los precios de la tienda vuelven a verse. Queda por comprobar en pantalla el resto
  de cifras afectadas, incluidas las recompensas de misión. Dos ventanas de unos cuatro segundos a 30,0 fps y ningún
  error KGSL observado durante la prueba.

### Novedades de v1.7.2-rp5

- **El destello del sol puede apagarse cuando el sol queda tapado.** El port lanza una consulta de oclusión real de
  Vulkan para las sondas de luz del juego (una tira de 4 vértices con prueba de profundidad y sin escribir color, entre
  el reinicio del contador y su informe) y escribe en la memoria del juego las muestras medidas cuando la GPU termina;
  los demás informes de muestras siguen siendo sintéticos. En la prueba del desierto, el destello se apagó al quedar el
  sol detrás de las rocas: con el sol a la vista, 36.964-53.846 muestras (con destello); tapado, 41-656 (sin
  destello). El fichero `sin_oclusion` desactiva en vivo la medición real y vuelve al informe sintético.
- Pruebas de la versión final: 6 cargas seguidas bien y bien también con HOME durante *CARGANDO*; ~30 fps en todas
  las pasadas. En la tanda final, dos pasadas de 8 minutos contra la 1.7.1 dieron más intervalos de presentación de
  más de 40 ms en las ventanas muestreadas en la 1.7.2 (270 y 212 frente a 148 y 164), pero la A/B posterior con el
  mismo APK, con la oclusión real y con informes sintéticos (`sin_oclusion`), no reprodujo ese empeoramiento (142 y 179
  con oclusión, 180 y 193 sin ella).
- **Se publica con dos cuelgues de GPU recuperados en su tanda final**, por decisión del autor del fork. La tanda
  duró unos 75 minutos en total, incluidas las pruebas de ambas versiones. El kernel registró dos cuelgues recuperables
  con la 1.7.2, uno durante la serie de cargas y otro en una pasada de ocho minutos; ninguno en las dos pasadas de la
  1.7.1 ni en las cuatro posteriores de la 1.7.2. Ya se habían observado cuelgues similares. Sigue sin determinarse si
  el cambio de oclusión influyó; se sigue investigando.
- No se volvió a probar el brazo del Goliat con la cámara en movimiento ni la ciudad en ruinas nublada (allí el juego
  no lanza la sonda del sol).

### Novedades de v1.7.1-rp5

- **El destello del sol ya no parpadea.** El arcoíris del sol, comprobado frente al brazo del Goliat en la fábrica,
  desaparecía unos 4 de cada 8 fotogramas. El juego pone a cero el contador de oclusión antes de cada informe de
  muestras observado y el port lo ignoraba: el contador crecía sin parar y el juego daba el sol por tapado. Encaja
  con que su mitad baja se volviera negativa cada ~4 fotogramas. Medido en la consola con el mismo encuadre: sin el
  arreglo, 42 saltos de intensidad en 5 segundos; con él, ninguno. Los informes siguen siendo sintéticos: todo cuenta
  como visible, así que el destello también sale cuando el sol está en pantalla pero tapado por una estructura
  (cuando el sol sale del encuadre, el juego lo quita como en la consola). Desde la 1.7.2 la oclusión se mide de verdad.

### Novedades de v1.7.0-rp5

- **Paquete nuevo: `io.github.ninohfox.nierport`.** Se instala como otra app, junto a la anterior
  (`io.github.iamwilmar.nierport`), en lugar de actualizarla. La primera vez hay que volver a elegir la carpeta del
  juego y dar el permiso de *Acceso a todos los archivos*. No abras las dos a la vez, y desinstala la vieja cuando
  compruebes que la nueva va bien. Las partidas y `logros.bin` están en tu carpeta del juego y se conservan al elegir esa
  misma carpeta.
- **Mundo oscuro al cargar partida, arreglado.** En algunas cargas (cerca de la mitad, en el campamento del desierto),
  edificios y terreno salían sin luz, como si les faltara la textura, hasta reiniciar la app. La causa: el port guarda
  en la GPU copias de los datos que calcula la propia GPU, y algunas sobrevivían a que el juego liberara esa memoria
  y cargara en ella otra cosa. Ahora, cuando el juego crea o libera un bloque de memoria, se tiran las copias que caen
  en él. Probado: 22 cargas seguidas bien en las pruebas previas a la versión final (10 de 10 y 12 de 12), y la versión
  final carga bien, también si se pulsa HOME en plena pantalla *CARGANDO* y se vuelve. Con la 1.6.0 el fallo se
  reproducía en esa misma partida.
- **El panel y la pantalla de inicio, en tu idioma.** El panel de ajustes y la pantalla de elegir carpeta salen en
  español o en inglés según el idioma de Android. Las opciones que se aplican al volver a abrir la app dicen
  *NECESITA REINICIAR*. *LSFG 60 FPS* también lo dice, aunque con la DLL presente al abrir el juego se aplica en vivo.
- **Revisión completa del código**, buscando fugas de memoria, fallos raros y código sin usar:
  - ventana y swapchain: se rehace si Android la invalida, y se reintenta si falla al rehacerla; antes la pantalla podía
    quedarse negra al volver del segundo plano;
  - sonido: si el sistema rechaza abrir el audio, se reintenta a los 2 segundos en lugar de quedarse mudo;
  - las lecturas y escrituras de ficheros cortas o interrumpidas por el sistema se completan;
  - `logros.bin` no se sobrescribe con una lista vacía si no se pudo leer;
  - memoria que se perdía por cada hilo, y comprobaciones de los módulos del juego al cargarlos;
  - se retiró código sin uso.
- Comparada con la 1.6.0 en la misma partida, en cuatro pasadas alternadas de 8 minutos: ~30 fps de media en todas,
  con un 11,3-15,1 % de fotogramas de más de 40 ms en la 1.7.0 frente al 12,3 % de la 1.6.0. El uso de memoria
  se solapó con el de la 1.6.0 y no mostró crecimiento sostenido durante la prueba. Los límites conocidos están en la
  nota del principio, incluidos los cuelgues de GPU raros (aún sin causa conocida; ninguno en esas pasadas). El parpadeo del destello del sol se corrigió en la
  1.7.1.

### Novedades de v1.6.0-rp5

- **Logros en el idioma correcto.** El juego numera sus idiomas en otro orden que el menú, y la lista de logros salía
  en otro idioma en francés, italiano, alemán, ruso, neerlandés, chino y coreano (en español, inglés y japonés iba
  bien). Ahora sale en el idioma elegido en los ajustes del juego. Además, en chino los títulos se toman del fichero
  del juego que sí los tiene (antes habrían salido como «#1», «#2»…) y los títulos que el juego parte en dos líneas
  salen enteros (por ejemplo, en francés, *Début d'une autre bataille*).
- **Descripciones solo de los logros conseguidos.** En un logro bloqueado, tocar la fila (o pulsar A) enseña solo su
  título; en lugar de la descripción sale `???????` hasta que lo consigues.
- **Textos ajustados a su sitio.** Si un texto de la pantalla de logros no cabe en su sitio (por ejemplo el botón
  *ДОСТИЖЕНИЯ* en ruso, o un título largo), se reduce el tamaño de la letra hasta un mínimo (por debajo de él se
  cortaría).
- **Nuevos interruptores en el panel de ajustes.** En el panel que sale deslizando desde el borde derecho hay dos filas
  nuevas:
  - *DLC gratuito*, encendida de serie. Apagarla crea el fichero `sin_dlc` (y encenderla lo borra); el cambio se
    aplica la próxima vez que abras la app.
  - *LSFG 60 FPS*, la generación de fotogramas con `Lossless.dll`; si la app no encuentra la DLL sale en gris, con
    el aviso *FALTA LOSSLESS.DLL*, y no se puede encender. Se lee en
    vivo, más o menos una vez por segundo; si la DLL no estaba al abrir el juego, hay que reiniciarlo para que
    funcione. Apagarla crea el fichero `sin_lsfg` (encenderla lo borra y crea la carpeta `lsfg` si no existe); nunca
    toca la DLL.
- **La pantalla de logros, con el aspecto de los menús del juego.** Medido en el menú del juego en la consola: el
  fondo con su degradado hacia los bordes, su retícula y su dibujo de líneas y arcos (quieto; en el juego se desliza
  despacio); las filas dejan ver el fondo como las del juego, la elegida con su sombra y sus líneas, y el título con su
  sombra. Abajo, la barra de ayuda de los menús, con la leyenda de botones del juego (*Seleccionar / Confirmar /
  Atrás*, con las palabras de sus propios ficheros en cada idioma); tocar *Atrás* cierra la pantalla. El botón
  *LOGROS* del menú, en el mismo sepia que las pestañas.
- **El stick izquierdo mueve de una en una.** En la lista de logros, un toque breve del stick bajaba dos filas; ahora
  se comporta como la cruceta (una fila y, si lo mantienes, repite).
- **Avisos de versión de este fork.** Los avisos y el botón *Descargar* miran ahora las releases de este fork (antes
  miraban las del port original), y la APK lleva su versión completa (`1.6.0-rp5`), así que avisa cuando sale una
  versión nueva del fork.

### Novedades de v1.5.0-rp5.5

- **Descripciones de los logros.** Cada fila de la lista de logros muestra ahora, debajo del título, una línea con lo
  que hay que hacer para conseguirlo, en los 11 idiomas del juego (el que tengas elegido en sus ajustes). Los ficheros
  del juego no traen descripciones, así que las incluye el port: son los textos oficiales de Steam en japonés, inglés,
  francés, italiano, alemán, español, coreano y chino simplificado y tradicional; el ruso y el neerlandés, que Steam no
  tiene, son traducciones propias del port con los términos del juego. Como el título, la descripción de un logro sin
  conseguir queda oculta (`????`) hasta que tocas la fila (o pulsas A), porque puede destripar la historia; otro toque
  la vuelve a ocultar. Si una descripción no cupiera en una línea, se reduce el tamaño de letra hasta un mínimo (por
  debajo de él se cortaría; la descripción más larga en español cupo a tamaño completo en la RP5).
- **El DLC gratuito, activado de serie.** El único DLC del juego, *6C2P4A118680823* (gratuito y exclusivo de Switch:
  réplicas del cuerpo de 2P, 9P y P2, uniformes de YoRHa 1 y 2, prototipo de uniforme YoRHa, los aspectos de pod
  *Mama* y *Carrier*, máscaras de zorro blanca y negra, adorno bajo la luna y adorno floral antiguo), no trae datos: es
  solo un código de desbloqueo, un fichero `data500.cpk` con `dlc/custom_01.txt` = `1`; los objetos ya están en el
  juego base. El port responde ahora al juego que el DLC está instalado y le sirve ese fichero, así que el juego arranca
  como si lo tuvieras y los objetos aparecen en *Objeto → Objetos clave*, sin copiar nada. El fichero no se toma del
  juego: lo genera `tools/dlc_cpk.py` (sale idéntico byte a byte al original) y la app lo escribe la primera vez en
  `aoc_port/1/` dentro de la carpeta del juego. Si ya tienes tu propio DLC extraído en `aoc/1/` (o en la ruta de
  `rutas.txt` con `aoc 1=`), se usa el tuyo; esa carpeta debe tener `data500.cpk` en su raíz. Para no tenerlo, crea un
  fichero vacío `sin_dlc` en la carpeta del juego (se lee al arrancar el juego).
- **Probado** en una Retroid Pocket 5 cargando la misma partida con y sin DLC: con DLC, *Objetos clave* muestra los
  objetos del DLC (se vieron los nueve primeros de la lista: Mama, Carrier, réplicas, uniformes, máscara de zorro…); sin DLC (`sin_dlc`) está vacío. La lista de logros con descripciones se comprobó en español en la RP5
  (incluida la más larga y el ocultar/enseñar); los demás idiomas no se han visto en el aparato. El contador mostró 30
  fps en las capturas (no se midió la cadencia de fotogramas, que sigue siendo la medida en rp5.3) y no hubo ningún
  fallo de la GPU en el registro del kernel durante las pruebas; las partidas no se tocaron.

Port nativo para Android de la versión de consola de **NieR:Automata The End of YoRHa Edition**. El código ARM64 del juego corre directo en la
CPU y este proyecto reimplementa el SDK de la consola y la API gráfica NVN sobre Vulkan.

- **Necesitas tu propia copia del juego**, versión 1.0.2, con el ExeFS y la RomFS ya extraídos en tu consola, como
  carpetas normales. Salen de tu propia copia: si tu consola tiene firmware modificado, sus herramientas homebrew los
  extraen. La app solo lee esas carpetas y te dice qué falta si algo no está. Este repositorio no tiene código ni
  archivos del juego (solo las descripciones cortas de los logros, citadas de Steam y acreditadas en
  THIRD_PARTY_NOTICES.md).
- Descarga la APK de [Releases](https://github.com/Ninoh-FOX/nier-recomp/releases/latest) e instálala. Copia esas carpetas al
  dispositivo, abre la app, dale el permiso de archivos, elige la carpeta y pulsa *Iniciar juego*.
  Las partidas y la caché de shaders se guardan en esa misma carpeta.
- Hecho exclusivamente para la Retroid Pocket 5 y la Retroid Pocket Flip 2 (Snapdragon 865, Adreno 650): todo está
  ajustado a ese chip y a sus límites (30 fps fijos con presupuesto de 33 ms por frame, ~2,7 GB de memoria libre, núcleos
  grandes para el juego). Probado en la Flip 2.
- Los botones quedan donde están en la consola original del juego en los dos modos del mando de la Retroid (Xbox y
  Retro), y cualquier otro mando, por USB o Bluetooth, se lee por posición. Deslizando un dedo desde el borde derecho de
  la pantalla sale un panel de ajustes, con el interruptor del contador de FPS, el de volver a elegir la
  carpeta y el del DLC gratuito. Con la carpeta ya elegida, la app abre el juego directamente.
- En ese panel también está *Guardar reporte*: el log, una captura del momento en que abriste el panel e información del
  aparato van a `reports/` dentro de la carpeta del juego, sin enviarse a ningún sitio; para avisar de un fallo, abre un
  [issue](https://github.com/Ninoh-FOX/nier-recomp/issues) y adjúntalos. Y los *avisos de versión* (encendidos de serie): al
  abrir el juego, la app pregunta a la API pública de GitHub cuál es la última release de este fork (una sola petición, sin cuenta ni
  datos tuyos) y, si hay una más nueva, lo avisa y *Descargar* abre su página. Apagados, la app no usa la red.
- Proyecto de fans, gratis (las donaciones son opcionales y no desbloquean nada), sin relación con el fabricante de la consola ni
  con Square Enix, PlatinumGames.
- Si quieres apoyar el trabajo: [ko-fi.com/iamwilmar](https://ko-fi.com/iamwilmar). Es opcional y no desbloquea nada: todas las versiones son gratis e iguales para todos.
