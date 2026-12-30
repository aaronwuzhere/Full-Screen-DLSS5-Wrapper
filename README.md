# Full-Screen Wrapper for DLSS5 (Custom Fork)

Custom fork of [ThioJoe/Full-Screen-DLSS5-Wrapper](https://github.com/ThioJoe/Full-Screen-DLSS5-Wrapper). See the upstream README for screenshots, full feature overview, and background, or [Readme_Advanced.md](Readme_Advanced.md) for technical details.

> [!NOTE]
> Unofficial fork, not associated with Nvidia or ThioJoe. Custom builds here are not Authenticode code-signed (Windows SmartScreen may prompt on first launch), though the app still verifies NVIDIA's cryptographic signature on loaded NGX DLLs at runtime.

## Changes in This Fork

- **Post-NR Super Resolution & Pre-Downscale (`1..8`)**: Runs DLSS Super Resolution **after** DLSS 5 Neural Rendering (instead of before), and adds a **Pre-downscale** slider (`1`–`8`, CLI `--downscale`) on the **Advanced** tab (`1` = original size, `2` = quarter area / half each axis e.g. 4K → 1080p, `3` = ninth area / third each axis e.g. 4K → 720p, up to `8`). Motion estimation, depth, and neural rendering run at the downscaled working size, then DLSS Super Resolution upscales back to the target resolution (or falls back cleanly to bilinear presentation past SR's 3x range). Saved with startup settings and `F1`–`F12` presets (`v2` format with automatic `v1` compatibility).
- **F1–F12 Presets**: Dedicated **Presets** tab to save and clear full Control Panel settings per slot (`F1`–`F12`). Press an assigned key to activate, press the same key again to toggle neural rendering off, or press another assigned key to switch directly. Only assigned keys are registered globally (`MOD_NOREPEAT`), and presets are persisted atomically to `FullScreenWrapperForDLSS5-presets.cfg`.
- **Legacy Shortcuts Removed**: Removed the legacy `Ctrl+Alt+Shift` shortcuts (`O`, `C`, `Q`, and split-divider drag) so only assigned `F1`–`F12` preset hotkeys are registered globally.
- **Automatic Startup Settings Persistence**: Saves all Control Panel settings (model on/off, tuning values, display/split position, motion/SR/view/capture settings, and active `F1`–`F12` preset) to `FullScreenWrapperForDLSS5-settings.cfg` and restores them automatically on launch. Explicit CLI flags override saved values.
- **0.1 Slider & Spin-Arrow Precision**: `Local structure`, `Local tone`, and `Skin structure` sliders and spin arrows step in `0.1` increments (instead of `1.0`), while preserving arbitrary typed 2-decimal values.
- **Custom App Icon**: Replaced `Icon.ico` with a custom multi-DPI Split-Screen Neural Prism icon.

## Download & Quick Start

1. Download `FullScreenWrapperForDLSS5.exe` from the latest [Release](https://github.com/aaronwuzhere/Full-Screen-DLSS5-Wrapper/releases) (direct link [here](https://github.com/aaronwuzhere/Full-Screen-DLSS5-Wrapper/releases/latest/download/FullScreenWrapperForDLSS5.exe)).
2. Place `nvngx_dlssnr.dll` (and optionally `nvngx_dlss.dll` for Super Resolution) in the same folder as `FullScreenWrapperForDLSS5.exe`. Requires an RTX 50-series GPU and NVIDIA driver `616.64` or newer.
3. Run `FullScreenWrapperForDLSS5.exe` (or pass `--help` from a terminal for CLI options).
