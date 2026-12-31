# PS5 Pro PSSR and FSR 3.1 frame generation

**Experimental.** The graphics changes pass host and software Vulkan tests. On GTA VI 01.003.001 the public build stopped at the version check before any of the new graphics code ran. There are no console performance or image quality results yet.

## Why the original build stalled

With PSSR active, the stock ViceFX 1.1.3-test2 startup log reported a TAA image size of `0 x 0 -> 0 x 0`. The allocation check rejected frame generation even though the game was using a separate upscaler.

The PSSR path now reserves a bounded store for FSR 3.1 ×2. It uses the motion and depth images captured before PSSR to size each frame. A 2560×1440 source uses the existing 1920×1080 intermediate buffers. Only the interpolation inputs are reduced. The game keeps its own rendering and presentation settings.

The FSR 3.1 path skips interpolation if the next capture is missing or stale. A change in source dimensions primes the history again. The original TAA path still checks the TAA dimensions at startup.

## Build compatibility

The base is [ViceFX 1.1.3-test2](https://github.com/windystrife/ps5-vicefx/releases/tag/v1.1.3-test2), including the release source diff. The optional `PSSR_ONLY=1` target in `toolchain/fsr4/build-f1-wsl.sh` omits neural upscaling models. Its default target is 01.003.001. It checks for the three [upstream version tables](technical.md#what-is-tied-to-the-game) before compiling. They are private and omitted from this repository. A maintainer with those tables must build the 01.003.001 version.

The public source supports `PSSR_GAME_VERSION=01.002.001` for PPSA38500. That build cannot validate 01.003.001. Keep the version checks enabled.

## Pro profile and hardware acceptance

Use PSSR with the game’s Pro preset and default scale. Leave the base preset, 35% override, jitter override, texture bias override and extra sharpening disabled. Keep the stock vignette, dark edges, depth of field and lens flares. Select FSR 3.1, ×2, full frame rate, 120 Hz output and motion blur off. Keep early capture and optical flow enabled. The build leaves user settings under ViceFX control.

Verify the active upscaler and the applied patch list after launch. Check for a fresh frame counter, FSR3 as the active engine, one generated frame per real frame and sustained output above the real frame rate during gameplay. A 120 Hz output mode alone cannot establish that frames were generated. Compare camera pans around hair, foliage and HUD text with generation on and off. Check the first frames after a pause and a resolution change for stale history.

## Local checks

Run from the repository root with the host prerequisites from the test scripts.

```sh
bash native/m3b3/tests/run_pssr_fg_test.sh
bash native/m3b3/tests/run_fg_down_test.sh
bash native/m3b3/tests/run_fg_down_gpu_test.sh
bash native/m3b3/fsr4/tests/run_f5_test.sh
bash native/m3b3/tests/run_menu_test.sh
```

ViceTuner [v2.4.4](https://github.com/HSgod/ViceTuner/tree/12ba5e1b3fe782d8b399f63d06fc7af7dbb3297c) informed the separation of PSSR and TAA. The capture path and shader passes are ViceFX’s own.
