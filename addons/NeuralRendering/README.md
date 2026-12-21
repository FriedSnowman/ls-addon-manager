# DLSS Neural Rendering

`DLSSNR02` is the new NVIDIA-only addon. It processes **original real captures before LSFG**:

`capture -> original-image NVIDIA Optical Flow -> NR (1–10 passes) -> OptiScaler composition -> optional Picture adjustments -> LSFG analysis/interpolation -> presentation`

It never enhances generated frames or reuses an earlier neural edit. AMD NR is absent. The independent DLSS, FSR and XeSS upscaler addons are preserved; they operate later, at the NIS stage.

## Setup and supported profile

Install the matching manager (API 1.5) and this addon together for the fastest handoff. API 1.4 still works with the legacy callback. After a Steam update, use **Repair** in the updated installer. Enable NR in the manager and select **WGC** in Lossless Scaling. With frame generation off, choose Scaling Off or NIS. Select your user-provided `nvngx_dlssnr.dll` in the addon panel. The default location is beside `LosslessScaling.exe`. The model is never bundled or downloaded.

| Lossless Scaling | Frame generation | Original DLL SHA-256 |
|---|---|---|
| 3.3.0.0 | LSFG 4, LSFG 3, Off | `91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540` |
| 3.2.2.0 | LSFG 3, Off | `626b196d799606cd4250b7b29e04228692ab70cf56a5d1bbb56d748c8219f0eb` |

LSFG 4 builds colour history and motion inputs in one pass. The manager supplies the enhanced real capture to that pass. On the moving grid, some interpolated frames showed streaks near the borders even with NR off. **LSFG 3** gave the cleanest edges in that test. To keep LSFG 4, try **Flow Scale 100%** in Lossless Scaling. This is separate from NR's working resolution. The manager leaves both settings and LSFG's generated frames unchanged.

The manager requires Windows 11 24H2 (build 26100) or newer, a verified LS DLL from the table above and **Capture API → WGC** before scaling can start. These checks apply even when NR is disabled.

Newer user-provided model DLLs are accepted if they expose the required D3D12 NGX functions and initialize successfully. An NVIDIA GPU with compatible NVOFA and model capabilities is required. Model initialization or processing errors pause the current capture until Retry initialization or an explicit disable.

SDR Rec.709 and linear scRGB are supported at the capture boundary. Direct HDR10/PQ capture is not enabled. scRGB's unit is 80 nits; reference white defaults to 203 nits. Real game depth, exposure, jitter, masks and engine motion vectors are unavailable. Constant depth 1 is a compatibility input, not estimated geometry. Synthetic pipeline tests passed with these DLLs:

| Model version | SHA-256 |
|---|---|
| 310.8.0.0 | `e16bcf15e16e13f527491cdf7845b2fe6521a738d8f7c9c721866a8496e1fc8e` |
| 310.9.16.0 (unsigned compatibility build) | `cdfa6c1ec784867182164c7836f324f087b5c9f374d0c9fe46f54999feabf3ed` |

The 310.9.16.0 tests cover Default, Original and Fast model creation/evaluation/retirement, live model switching, SDR/scRGB output, native and half working resolutions, scene resets, overload and initialization recovery. D3D12 validation reported zero errors. Other DLLs and gameplay across hardware still need validation.

**Model** selects Default (the DLL chooses), Original (A), or Fast (B). Fast requests preset 2, the smaller network included in 310.9.16.0 and later; Original requests preset 1. This mapping is documented in the [runtime model research](https://github.com/mauri870/dlssnr-pytorch#the-lighter-network-3109160-and-later). An older DLL may ignore the Fast hint and keep using its original network. The existing Preset 3 option remains available for saved configurations.

## Settings mapping

Model and composition controls use the pinned OptiScaler implementation's values directly. There is no conversion of retired DLSS5NR01 settings; the new addon has a separate ID and schema.

**Restore defaults** restores the model and composition values below, keeping the selected model file, working resolution and flow settings. Existing saved adjustments are preserved until this button is used. Composition is under **Composition (advanced)**. scRGB reference white defaults to 203 nits.

| Setting | Value / meaning | Default |
|---|---|---:|
| Multipass | Off = one evaluation; 2–10 sequential model evaluations on the same real capture | Off |
| Model | `DLSSNR.Hint.Render.Preset`: Default 0, Original (A) 1, Fast (B) 2, legacy Preset 3 | Default |
| Style | `DLSSNR.Style`, 0–2; upstream names Default/Natural/Cinematic | 0 |
| Intensity | `DLSSNR.Intensity`, 0–2; **100% = 1**, 50% = 0.5 | 1 |
| Local structure | `DLSSNR.LocalStructureStrength`, 0–2 | 0.8 |
| Local tone | `DLSSNR.LocalToneStrength`, 0–2 | 0.3 |
| Automatic skin detection | `DLSSNR.UseAutoMask`; enables the Skin structure control below it | On |
| Skin structure | `DLSSNR.SkinStructureStrength`, 0–2; adjusts detected skin detail when automatic detection is on | 0.8 |
| Detail | `gTransferStrength`, 0–4; 1 applies the model's luminance edit, 0 removes it | 1 |
| Colour | `gColourStrength`, 0–4; 0 preserves the original palette, 1 uses model colour, >1 boosts chroma | 1 |
| Maximum luminance ratio | `gMaxRatio`; two-sided luminance bound, e.g. 2 means 0.5×–2× | 2 |
| HDR proxy | `gReversibleMode`: 0 knee, 1 Neutwo composed, 2 Neutwo replace, 3 hybrid composed, 4 hybrid replace | 0 |
| Reconstruction | `gTransfer`: 0 classic, 1 matched same-frame residual | 1 |
| scRGB reference white | `gWhitePoint = nits / 80` in the linear captured image | 203 nits |
| Apply model result | `gApplyModel`; off compares the original while processing stays active | On |
| Working resolution | Explicit per-axis percentage; width/height are floor(capture dimension × percent / 100), with no hidden cap | 100% |
| Flow grid | NVOFA physical grid spacing: 1, 2 or 4 input pixels; independent of NR working resolution | 4 |
| Flow quality | NVOFA slow/medium/fast | Medium |

Slider limits also apply to typed values. Skin structure keeps its value while automatic detection is off. Legacy negative skin settings are converted once to the saved Local structure value; Skin structure is then independent of Local structure.

Replace proxy modes decode the model image directly and bypass the normal composition controls. In composed modes, detail 0 and colour 0 together give the original. Intensity 0 alone is a model control and can still change the picture at reduced resolution. The native SDR pipeline's intensity-zero identity is tested. Apply-off retains the exact original handoff (including negative scRGB components) while the backend continues.

HDR proxy and reference white apply on the next capture. A change to the scRGB input curve or white level resets optical flow and all model histories. SDR and changes between composed and replace on the same curve keep their histories. Model, working size and flow settings rebuild after the control is released. Capture waits during rebuilding.

Flow compares **current original to previous accepted original**. NVOFA S10.5 vectors are divided by 32 and scaled separately by workingWidth/captureWidth and workingHeight/captureHeight. NR receives working-pixel displacement with MV scale 1. Flow cost is diagnostic and does not attenuate vectors. This differs from OptiScaler's usual game-vector input; no numerical mapping to an undocumented LSFG flow texture is assumed.

Shortfuse/RenoDX composition inspired upstream OptiScaler, but controls from other revisions are not automatically interchangeable. This build pins OptiScaler `973761621353b99bee3dc7d4bb27b117fef2644f`; the exact shader and licences ship with the corresponding source. The parity test compares against that revision, not an evolving upstream HEAD.

## Picture

**Picture > Enable picture adjustments** is off by default. It adjusts the finished DLSS5 image at capture resolution, before Lossless Scaling's scaling and frame generation. It is independent of the model and composition controls. Slider changes apply on the next capture without rebuilding the model or resetting its history.

| Control | Range | Neutral |
|---|---|---|
| Exposure | -4 to +4 stops; +1 doubles linear light | 0 |
| Contrast | -2 to +2; smooth luminance contrast around middle grey | 0 |
| Midtones | -2 to +2; darken/brighten middle tones | 0 |
| Shadows | -2 to +2; deepen/lift dark areas, keeping black | 0 |
| Highlights | -2 to +2; lower/raise bright areas | 0 |
| Saturation | 0 to 4; 0 is monochrome | 1 |
| Vibrance | -1 to +2; preferentially boosts muted colours; negative values mute them | 0 |
| Temperature | -2 to +2; cooler/warmer relative balance, not Kelvin | 0 |
| Tint | -2 to +2; greener/more magenta | 0 |
| Sharpening | 0 to 4; 0–1 suppresses halos, above 1 allows stronger edge overshoot | 0 |

Turning Picture off preserves its values. **Reset picture** returns only these ten sliders to neutral, keeping the switch as it was. The model's **Restore defaults** does not reset Picture. **Apply model result** off still shows the exact original, bypassing Picture too, while NR continues processing.

SDR is decoded from sRGB to linear light for exposure and colour adjustments and encoded again at output. Tone curves keep SDR black and white fixed; exposure at extremes can still clip SDR. Out-of-gamut SDR colour is reduced toward the same luminance. scRGB uses the existing reference-white value to locate tonal regions; it retains HDR values above 1 and signed colour channels, with only the FP16 storage bound at output. Saturation/vibrance operate around Rec.709 luminance; vibrance does not detect skin. Sharpening precedes grading and uses a five-sample cross. Up to 1 it stays inside the neighbourhood's luminance range; above 1 it progressively permits overshoot, reaching 75% of that range at 4, with a maximum 8x luminance gain. Strong settings intentionally allow halos and amplified noise. There is no temporal filtering, grain, HUD mask or image history in this stage. Highlights cannot recover detail already clipped in the input.

NR 1.2.2 expands these ranges without rescaling existing settings or changing defaults. Contrast and midtones beyond +/-1 extend their original curves with a second monotonic stage, avoiding inverted gradients. `neural_picturetest --capture-output <file>` and `--verify-output <file>` compare 100 SDR/HDR images at settings within the original ranges between builds.

The active shader **replaces the final D3D11 copy** in one dispatch. There is no extra image texture, copy or fence. Off or neutral uses the copy path without Picture constant-buffer work. The Picture shader and 48-byte constant buffer are created lazily on the first active frame and retained until the pipeline retires. Existing NR GPU timing covers the D3D12 stages and excludes the D3D11 handoff.

The pinned composition clamps negative scRGB channels. During handoff, both the copy and Picture shaders use the original capture to retain signed colour in composed modes. For edited pixels, the correction follows the amount of original chroma remaining, so a neutral replacement stays neutral. This is an estimate for changed colours. Detail and Colour both at zero use the capture directly before Picture. Replace modes use the decoded model image alone.

`neural_picturetest` runs the actual shader through D3D11 WARP with validation: exact bypasses and lazy resources, one-dispatch handoff, linear exposure, signed/HDR range, colour adjustments, monotonic extreme tone curves, sharpening bounds, alpha/source preservation and constant-buffer restoration. It needs the Windows graphics debug layer. `neural_pipelinetest <model> --picture --debug` adds real NVIDIA pipeline coverage, including live controls without history resets, apply-off comparison and optional `--passes 2`.

## Multipass

**Multipass**, below **Automatic skin detection**, selects Off, 2, 3, …, 10. Off retains the original single-pass model settings, GPU operations and composition; it does not disable Neural Rendering. Existing configurations default to Off (stored as one pass). One pass allocates no extra model features or scratch images. Restore defaults also restores Off.

The chain follows [OptiScaler PreSR-Multipass's design](https://github.com/wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass/blob/main/OptiScaler/dlssnr/design/pre-sr-multipass.md): each pass owns a persistent model and independent temporal history. Later passes inherit the selected model controls with local tone set to zero. The input is encoded once, model outputs alternate between two working textures, and the final answer is composed once against the untouched original input. Flow is still calculated once from original captures; every pass receives the same current-frame guides and reset. The pinned composition shader is unchanged.

Extra passes add model time and model-history VRAM, plus one working-size RGBA16F scratch texture in each of the three frame slots. They can strengthen the effect, including unwanted artifacts. The model timing reports the entire chain. Changing the count rebuilds on control release; capture waits for all requested features to finish initialization. A failed extra pass pauses processing with its pass number, just like other NR failures; no partial result or fewer passes are silently substituted. Initialization and retirement are fenced, with all feature handles released before shared runtime shutdown.

On RTX 5080 with model 310.9.16.0, the one-pass build matched all 108 pre-change output images byte-for-byte across the six pipeline scenarios. Two-, three- and ten-pass debug runs passed SDR/scRGB, native/reduced working size, scene resets, overload, model switching and live 1→3→2→1 switching with zero D3D12 errors. A copy-model fixture separately checks the pass resource chain through ten passes, independent histories, shared guides/resets, and creation/evaluation failures in passes 2, 3 and 10. This is synthetic validation; representative gameplay quality and pacing remain to be assessed.

## Timing, resets and failures

### Diagnosing a black screen or missing enhancement

The manager footer uses one line during normal operation, including idle/disabled states and brief settings changes. Warnings and errors expand it to show the current reason and recovery action first, then capture/NR measurements and system information. Content scrolls above the footer; the outer window does not add a second scrollbar. **Details** expands the unabridged diagnostics in either layout; **Copy** copies them for a bug report. Long rows show an ellipsis. The NR status refreshes twice per second independently of capture callbacks and the Settings tab, including while the first capture is blocked. Status transitions are written to `logs/LSAddonManager.log`. A blocked first frame must not leave the old “Waiting for a real capture” message hiding its error.

The original DLL's hash determines how the manager interprets the profile. LS 3.3 swaps the numeric WGC and DXGI values and assigns the old LSFG 3 value to LSFG 4. A matching version string alone cannot verify a build.

| Scenario / edge case | What the status means and what to do |
|---|---|
| DXGI or another capture API | Scaling is blocked. Select **WGC** in the active LS profile and start scaling again. |
| Windows build below 26100 or LS detects an older build | Scaling is blocked to prevent a silent fallback to DXGI. Check `winver`, update Windows if needed and turn off compatibility mode for LS. |
| Unsupported LS DLL, changed build, stale original DLL, or unreadable hash | Scaling is blocked. Use **3.3.0.0** or **3.2.2.0** and repair the manager installation. Details show the Windows build, original DLL version and verification state. |
| Unsupported frame generation | Disable NR, select LSFG 4 (LS 3.3 only), LSFG 3 or FG Off, then restart scaling. |
| FG Off with a scaler other than Off/NIS | Disable NR and select Scaling Off or NIS. Other scalers with FG on are not rejected by this rule. |
| Settings still being applied | Wait for LS; if it stays there, disable NR and restart scaling. A transition is not reported as a model failure. |
| Scaling not started; stopped, minimized, paused, or source not producing captures | Waiting/no new captures. After a quiet interval the status stops claiming current capture fps. These conditions cannot be distinguished reliably by the hook alone. |
| Compute dispatches arrive but no supported capture matches | The hook is active but has not recognized the real-frame stage. Check WGC/profile and restart scaling. This is different from receiving no dispatches at all. |
| Missing original LS DLL/device-creation entry point, import patch failure, MinHook/Dispatch hook failure, or shader-identification hook failure | Capture hook unavailable. The existing hook reports its failure; restart LS, repair the manager, and inspect Details/Logs. No extra hook probes are run. |
| LS D3D11 device creation fails | Reports the original HRESULT. A subsequently observed working device clears this transient device-creation error. |
| Shader has no recorded identity | Capture pauses with a shader-identification explanation. Restart LS and inspect hook installation; the addon does not guess an unrecognized shader's role. |
| HDR flag/format mismatch, direct PQ/HDR10, multisampled/array texture, invalid size/mips | Unsupported capture texture; Details retain dimensions, format, HDR flag, samples, array size and mip count. Disable NR and use SDR/scRGB. |
| Missing capture output/scaler input, non-mip-zero view, or unexpected dispatch shape | Reports the specific handoff/view mismatch. Restart scaling using the supported profile; report persistent failures with copied diagnostics. |
| Capture handoff allocation/view creation fails | Reports HRESULT and asks to reduce capture size/check VRAM. This is distinguished from an unsupported image format. |
| Addon not loaded, faulted, incompatible host API, or missing dependency | The manager shows the loader's error even when no addon reporter exists. Install matching manager/addon files or restart when the loader says a restart is required. |
| Another addon owns real-frame processing | Disable the conflicting addon and reload NR. A failed registration does not unregister another owner's callback. |
| No NVIDIA capture adapter / LS selected an integrated or other GPU | Select a compatible NVIDIA GPU for LS. The observed LS adapter is shown separately from the existing GPU-0 load sampler. |
| D3D12, shared-resource or shared-fence setup fails | Reports the failing operation and HRESULT; check the selected GPU/driver and restart LS. No speculative Windows settings changes are prescribed. |
| NVIDIA Optical Flow driver/API unavailable or incomplete; session/capability/format/resource setup fails | Reports the original optical-flow error/code; check GPU/driver support and update the driver if appropriate. |
| Flow grid unsupported | Select the default 4-pixel grid and retry; a driver rejecting that default still reports its error. |
| Capture outside optical-flow dimension limits | Reduce the game/capture resolution. NR Working resolution does **not** shrink optical flow's original capture input. |
| Missing user model | Select `nvngx_dlssnr.dll` with Browse. No model is downloaded automatically. |
| Missing addon forwarder | Repair/reinstall the matching addon package. |
| NGX core missing/unloadable, missing model exports, model init/create failure, unsupported parameter ABI, or parameter round-trip failure | Check the selected model and NVIDIA driver. Retry initialization or select a compatible model; keep the exact error/code in a report. |
| Invalid saved model/pipeline settings | Restore NR defaults and retry. Unknown internal errors retain their original text and suggest copying diagnostics rather than guessing a cause. |
| GPU/system allocation failure | Reduce capture/working resolution and disable Multipass. An allocation HRESULT does not prove VRAM exhaustion; both system and GPU allocations can fail. |
| Long initialization, pipeline retirement, free-slot wait, scene-summary wait, optical flow, model evaluation, composition, or LS handoff | Shows the observed operation and elapsed seconds. After three seconds it warns that capture is waiting. It does not declare a timeout/device crash or automatically bypass NR. |
| Model evaluation or an additional multipass initialization/evaluation fails | Pauses with the exact error (and pass number when supplied). Retry or disable; no partial/fewer-pass result is selected. |
| Device removed/hung/reset or failed safe retirement | Restart LS. Failed retirement stays fatal across toggling/retry because the old GPU objects cannot safely be reused. |
| Callback faults or returns false while still required | Manager reports the callback failure even though the callback cannot publish its own error. Disable NR and restart LS. |
| Resize, capture restart, model/working-size/flow change, sequence gap, or scene cut | Expected reinitialization/history resets, with fresh dimensions and per-epoch counters. Old initialization errors clear when a valid retry is requested. |
| NR disabled / Apply model result off / neutral picture controls | Disabling NR permits originals. Apply-off still runs NR and can still block; it is a comparison mode. Neutral Picture controls do not imply NR is disabled. |
| GPU sampler unavailable/stale, multiple GPUs, unknown CPU or driver | Show unavailable/unknown rather than inventing readings. GPU-0 utilization/VRAM is explicitly identified and may not belong to the LS adapter. Missing telemetry does not prevent NR. |
| Black pixels despite advancing captures and successful processing | The status cannot establish why the image is black: source content, protected capture, wrong target, another overlay/addon, display/HDR configuration, and driver behavior remain possibilities. Compare with NR disabled and collect diagnostics; no pixel scans, process inventory, overlay detection or invasive compatibility checks are added. |

Capture fps measures callback arrival, not game FPS or displayed/generated FPS. GPU timings are the last completed samples and are not a live measurement during a stall; zero initially means no completed sample. Counts are per pipeline epoch. CPU identity is cached from CPUID, the observed LS GPU/Windows driver comes from DXGI, and NVIDIA driver/load/VRAM uses the existing NVML sampler. Static metadata is not polled through WMI, external commands, registry scans, network requests, or new driver hooks.

`neural_statustest` loads the actual addon with a fake host and no GPU/model. It covers unsupported profiles, status refresh without Settings/capture completion, a blocked first-frame failure, old manager APIs, ownership conflicts, and reporter shutdown. Manager GUI tests cover reason ordering, capture observations and multiple-GPU attribution; offscreen previews cover DXGI, runtime mismatch and running states.

### Capture latency

Three slots retain images, allocators, descriptors and fences until both APIs finish using them. Initialization and retirement run on a worker. Capture waits for initialization, reconfiguration and a free slot. LSFG waits for the current image even under load. NR never substitutes a stale frame or automatically reduces quality.

NR 1.2.3 reuses the shared FP16 capture for SDR and skips resampling at native resolution for both SDR and scRGB. Optical flow still sees the full capture. On devices supporting typed BGRA8 writes and registration, the pack shader writes the registered input directly. Other devices retain the staged transfer. Only the flow diagnostic requests a cost map.

With manager API 1.5, NR writes a complete image without a preliminary copy. LSFG 4 gets a separate output. LSFG 3 can receive the final dispatch directly in its private history after the input has been read. WGC surfaces stay read-only. Apply-off runs the model and skips the unused resolve and handoff. With both composition controls at zero in a composed mode, Picture can still grade the exact original.

Automatic cut detection reads an eight-byte GPU summary of 1,024 original-image samples. It uses histogram and colour-change thresholds and waits for the current GPU summary without a frame deadline. GPU failures produce an explicit paused error. Hard cuts, sequence gaps, resize/device changes, reconfiguration and long gaps reset temporal state. This conservative heuristic cannot match game-provided scene metadata and can miss similar-histogram or gradual cuts. No production CPU frame/vector copy occurs.

The panel reports effective dimensions, per-epoch processed counts, CPU waits and completed GPU timings. The GPU submits the scene summary before resampling and flow packing so those operations can overlap the CPU wait. Flow timing includes scheduling, waiting and conversion. The CPU wait can overlap several stages and should never be added to GPU time. GPU timings come from retired slots. Capture intervals measure arrivals at the hook.

Version 1.0.1 follows an elevated capture-device GPU priority with a supported D3D12 HIGH queue; normal capture priority remains normal. Unsupported or rejected HIGH creation falls back to normal. DXGI and D3D12 priority numbers use different scales. Every five seconds, the manager log records effective priorities, capture/callback CPU percentiles, last completed GPU stage times, processed/reset counts and slot/summary waits. These measurements do not establish displayed frame cadence: the LS FPS counter alone cannot prove smooth interpolation. For a choppiness comparison, leave NR enabled and disable only **Apply model result**; processing continues with the exact original image passed to LSFG.

Validation includes synthetic ground-truth flow, composition parity, model recreation, SDR/scRGB pipeline tests, overload/recovery, and provenance comparisons through the real LS capture loop. Gameplay image quality and performance across hardware and drivers remain unvalidated.

The NR model has an independent lifetime: it does not initialize or shut down the process-wide NGX core used by standalone DLSS upscalers. Live coexistence tests verify each addon continues processing after the other is disabled.

### Measuring the handoff

Build the optional `neural_latencytest` target and run `neural_latencytest <model> [scalePercent=70] [lsfg=4]`. Mode 3 simulates a private capture history and mode 4 uses a separate output. Each run warms up 24 frames, then measures 120 synthetic SDR frames at 3840×1800 with preset 2. The `ready` interval starts with an available capture and ends at a D3D11 completion fence after handoff. It includes both Direct3D queues. It excludes WGC arrival, LSFG computation, presentation and display latency. The test drains each frame before starting the next.

For pixel parity, add `--writer 3` or `--writer 4` to `neural_pipelinetest` or omit the flag for the legacy callback. The manager capture probe reports the output, direct history and unchanged counts. Its verification mode reads back images, so use it for correctness checks only.

On an RTX 5080 with driver 616.92 and model 310.8.0.0, the following results compare the original pipeline with the benchmark added in `ba0c4b4` against NR 1.2.3. Each column gives the median of three runs for that statistic, alternating the builds in pairs. Times are milliseconds to a ready image.

| Simulated handoff | NR scale | Before median | After median | Before p95 | After p95 |
|---|---:|---:|---:|---:|---:|
| LSFG 4 | 70% | 9.612 | 9.257 | 9.907 | 9.546 |
| LSFG 4 | 100% | 15.317 | 14.828 | 15.767 | 15.614 |
| LSFG 3 | 70% | 9.657 | 9.240 | 10.061 | 9.594 |

At 3840×1800 SDR, omitting two FP16 images and one packed flow buffer per slot saves about 396 MiB of texture and buffer payload across three slots on the direct path. At native resolution the omitted working image raises that to 554 MiB. These estimates exclude allocation overhead and the unused flow cost map.

All three handoff modes matched the same 324 reference images byte-for-byte, including scRGB, Picture and multipass. Separate WGC checks on LS 3.3 verified the downstream consumers for LSFG 3 and 4 in SDR and HDR, including an LSFG 4 resize.

## Build and distribution

Visual Studio 2022 C++ tools, Windows SDK and CMake 3.20+: configure this directory, then build Release target `DLSSNR02`. Neither a proprietary NGX SDK nor the model is needed to compile. The pinned ImGui source is fetched unless supplied through `FETCHCONTENT_SOURCE_DIR_IMGUI`; source packages include it in `dependencies/imgui`.

`neural_forwardertest` checks runtime loading, model selection, independent feature handles and failure recovery with test DLLs, without a GPU or proprietary model. Hardware tests: `neural_flowtest`, `neural_compositiontest`, `neural_modeltest <model> [intensity=1] [preset=0]`, `neural_pipelinetest <model> [--debug] [--preset 0|1|2|3] [--passes 1..10]`, and `neural_multipasstest` (NVIDIA hardware/driver, no proprietary model required). For before/after pixel comparisons, run the old pipeline test with `--capture-output <file>` and the new one with `--verify-output <file>`, using the same model, preset and GPU. The manager's excluded `eam_captureprobe` target exercises the real LS DLL against its own source window; it never installs or modifies game/LS files.

GPL-3.0-only; see LICENSE and NOTICE.md. Binary packages include `NeuralRendering-source.zip` and attribution. The installer backs up only the retired plugin's owned executables/manifest, preserving user models, settings and unrelated files at their paths. The manager also refuses both retired folder IDs after manual overlay upgrades.
