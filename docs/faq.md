# Questions and answers

Short answers to the things people ask most. See the [README](../README.md) and the new [Neural Rendering guide](../addons/NeuralRendering/README.md) for supported profiles, controls and validation limits.

## Before you install

**What does it actually do to my Lossless Scaling?**
Lossless Scaling loads a file called `Lossless.dll`. LS Addon Manager takes that name and keeps the original as `Lossless_original.dll`. The manager checks scaling requests before forwarding them to the original DLL. Uninstalling restores the original file.

**Why is scaling blocked even with every addon off?**
The manager requires **Windows 11 24H2 (build 26100) or newer** and **WGC** in the active profile. On earlier versions of Windows, [Lossless Scaling falls back to DXGI](https://store.steampowered.com/oldnews/?appgroupname=Lossless+Scaling&appids=993090&enddate=0&feed=steam_community_announcements) even if you select WGC. Check `winver` and turn off Windows compatibility mode for `LosslessScaling.exe`. Select **Capture API → WGC** in the game's profile and start scaling again. The manager also blocks unverified LS DLLs because the numeric capture settings differ between releases.

**Does it touch my game?**
No. It runs inside Lossless Scaling, not inside the game. (Whether a game's anti-cheat has an opinion about Lossless Scaling itself is between you and the game; the manager does not change that, and cannot promise anything about it.)

**Which versions and games has it been tested with?**
The manager and Neural Rendering were tested with synthetic WGC captures through LS 3.3.0.0 and 3.2.2.0. The [addon guide](../addons/NeuralRendering/README.md) lists the verified runtime hashes. These checks do not establish image quality in individual games.

**What helps with streaks near the edges on LSFG 4?**
If you see streaks, try **Flow Scale 100%** in Lossless Scaling or switch to **LSFG 3**. The regular moving grid showed streaks even in stock LSFG 4. They were much less pronounced when we [offset the tiles](../tools/README.md#comparing-frame-generation-on-moving-tiles). The regular grid is a stress test, and its results can differ from gameplay.

**Steam or non-Steam Lossless Scaling?**
Either. Setup looks in Steam libraries and in usual places on every drive, and lets you pick any folder.

**Is it free? Is it safe to download?**
The manager is MIT-licensed; the new NR addon combines GPL-3.0-only source and includes corresponding source with its binaries. Vendor runtimes have separate terms; see [NOTICE.md](../NOTICE.md). Project-built files are **not signed**; Windows SmartScreen and some antivirus programs therefore
distrust them. You can build everything yourself from the source (see the README).

**Does it send anything over the internet?**
The manager does not poll releases or download replacements. Browser links open only when clicked. Build tools download dependencies; external NVIDIA binaries may have their own network behavior.

## Setup

**Setup says Lossless Scaling is running, but I closed the window.**
Make sure it has really quit: look for its icon in the notification area, and for `LosslessScaling.exe` in Task Manager, and close it there. Then press *Check again*.

**Setup did not find my folder.**
Choose *Use a different folder...*, then *Browse for the folder...*, and pick the folder that holds `LosslessScaling.exe`. If you pick the folder above it, Setup uses the Lossless Scaling folder inside it when there is exactly one. Setup remembers your choice.

**Why does Setup want administrator rights?**
Only when the folder is somewhere Windows protects, such as under `C:\Program Files`. Otherwise it runs as you. If you would rather not, use a copy of Lossless Scaling outside `Program Files`.

**I updated Lossless Scaling and the manager is gone.**
Lossless Scaling put its own `Lossless.dll` back. Run Setup: it offers *Repair*, keeps the new original, and puts the manager back. Your settings are untouched.

**Can I undo it?**
Yes. *Uninstall* in Setup puts Lossless Scaling's own file back (your addons and settings stay, or go to the backups folder if you choose that). Everything Setup replaces is copied to `backups\` inside the Lossless Scaling folder first.

**Can I run Setup from a script?**
Yes: `LSAddonManagerSetup.exe --silent install --folder "<folder>"` (or `uninstall`, `status`), with `--log <file>` to get the messages. The exit code is 0 when it worked.

## Using the manager

**Where did the window go?**
It hides to the notification area when you close it (Windows may put the icon under the ^ arrow). Click the icon, or press **Ctrl+Shift+F12**. *Settings* lets you change the key and choose whether the window opens when Lossless Scaling starts.

**Where are my settings?**
In `addons\config.json` inside the Lossless Scaling folder. *Settings > Save settings to a file* saves everything (the manager's and every addon's) to one file you can load back later or on another PC.

**A log line says `[Crash] unhandled exception` and Lossless Scaling closed.**
The manager writes a backtrace when the process it lives in crashes, so that the crash is not a mystery; it records the crash, it does not cause it. Frames in `coreclr.dll` are Lossless Scaling's own .NET code. Send the log with a bug report (below) if it happens again.

**Why is the Performance tab's GPU data missing?**
GPU load, power and temperature come from NVIDIA's driver library, so they only exist on NVIDIA cards, and are only read while the tab is open.

**Windowed mode or ReShade passthrough does nothing.**
Both are switched off until you turn them on in the *Features* tab. Windowed mode's virtual display has to exist before Lossless Scaling starts, so restart Lossless Scaling after switching it on.

**Can I move Lossless Scaling's FPS counter?**
Turn on *Features → Lossless Scaling overrides*, then choose **Top left**, **Top right**, **Bottom left** or **Bottom right** under *FPS counter location*. Keep **Draw FPS** enabled in Lossless Scaling. The selection is saved and applies immediately while scaling; switching the override off restores Lossless Scaling's own placement.

## DLSS 5 Neural Rendering

**Where do I get `nvngx_dlssnr.dll`?**
This project does not distribute or download it. Supply your own validated copy and select its existing path with **Browse** in the addon panel. The default is beside `LosslessScaling.exe`; browsing does not copy it. Other addons work without this model.

**How is compatibility checked?**
Once the manager accepts the Windows version, LS runtime and WGC profile, NR checks the frame generation mode, scaler and NVIDIA optical-flow capabilities. Every capture waits for NR, including during initialization or rebuilding. If NR pauses capture because of the frame generation mode or scaler, disable NR to change those settings. Retry initialization after correcting a model error.

**Can I share what worked on my card?**
Yes. Include the addon version, Lossless Scaling version, capture mode and a description of the result in an issue.

**How do I enable multipass?**
Set **Multipass**, below **Automatic skin detection**, to 2–10. The default **Off** preserves the existing single-pass rendering path. Each extra pass has its own temporal history, inherits the model settings with local tone zero, and adds GPU time and VRAM use. Composition happens once after the full chain. Pass-count changes wait for rebuilding; failures pause with an explicit error until retry or disable.

## DLSS, FSR and XeSS Upscalers

**The upscaler is on, but nothing changes.**
In Lossless Scaling choose **NIS** as the Scaling Type: the upscalers take the place of that pass. The addon's panel says what it is doing,
and when something is in the way, what (a card that is not NVIDIA's for DLSS, a frame format, a window layout). Ctrl+Shift+F7 switches
between the upscaler and NIS while you play.

**Why is the difference smaller than in a game with DLSS built in?**
A game with DLSS built in moves its camera by a fraction of a pixel every frame, and DLSS combines those frames into detail finer than the
game renders. Lossless Scaling only sees the finished frames, without those shifts, so the upscalers work as a very good upscaler and
anti-aliasing rather than adding new detail. The difference to NIS shows most in motion, on fine detail and foliage, and when the game
renders well below the screen's size (2560x1440 to 4K, for example); on a clean, low-detail game it is smaller. The
[upscalers' guide](../addons/Upscalers/docs/upscalers.md) has the settings that help most (the model, sharpening, stability).

**DLSS, FSR or XeSS?**
On an NVIDIA RTX card try DLSS and FSR: DLSS smooths edges better, FSR 3.1 costs less and keeps text crisper, and FSR 4 is the best in
motion but costs the most. On any other card, FSR, and on Intel Arc also XeSS, which runs on the card's matrix units there. XeSS is new in
0.9.12 and not yet tried in a game: reports are welcome.

**Does it work with HDR games?**
Yes. The standalone upscalers process scRGB and HDR10 frames in HDR mode and convert the result for the output. Check the last input and output under *Frame encoding* in Upscaling. Automatic infers HDR10 from the HDR NIS shader and the display's HDR state. If the picture looks washed out or too dark, try the SDR or HDR override.

## Reporting a problem

Open an issue at <https://github.com/Echo-Storm/ls-addon-manager/issues>. Attach the **diagnostics file** (*Settings > Create a diagnostics file*): a zip of your logs and settings that is only made on your PC and uploaded nowhere. Say what you did, what you expected, what happened, your Windows version, graphics card and Lossless Scaling version.
