# Standalone upscalers

DLSS, FSR and XeSS share this source tree. No neural-rendering engine is built here. See [the upscaler guide](docs/upscalers.md).

NIS replacement requires manager API 1.3 or newer. LS 3.3.0.0 and 3.2.2.0 share the verified SDR and HDR NIS shaders. The upscalers check the shader before reading or caching NIS viewports because unrelated LSFG passes can retain the same coefficient textures. Unknown shaders leave Lossless Scaling's work intact. The upscalers operate at the later NIS stage. DLSS Neural Rendering still processes captures before LSFG.

LSFG 4 uses a different flow layout. If you selected **LSFG flow**, the upscaler measures motion from frames while LSFG 4 is active and keeps the saved choice for LSFG 3. **None** still disables motion.

`nr_nistest` covers false NIS matches, HDR, viewport readback across intervening LSFG passes and preservation of an NR-transformed input. `nr_statustest` checks status publication without capture or Settings UI, failures and reporter shutdown/restart. Both run in the `scalers` suite of `tools/run_addon_tests.ps1`.
