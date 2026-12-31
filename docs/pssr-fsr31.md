# PS5 Pro PSSR and FSR 3.1 frame generation

**Experimental.** A PS5 Pro running GTA VI 01.003.001 passed the game version check, started FSR 3.1 with optical flow and presented generated frames while PSSR remained active. The game rendered at 2560×1440 and presented at 3840×2160. The worker confirmed that FSR 3.1 read the early capture before PSSR. Visual quality and long sessions remain untested.

## Smart Auto

With Pro mode set to PSSR and FSR 3.1 ×2 enabled, open **Upscaling → Display**. The default is **SMART AUTO**. The main page's **Mode** row shows the effective choice.

| Display | What it does |
| --- | --- |
| SMART AUTO | Selects unlocked ×2 at a measured 120 Hz. Uses 30→60 for a Remote Play signal, 60 Hz output, or an unknown refresh rate. |
| LOCAL | Follows HDMI refresh even when someone connects remotely. |
| REMOTE PLAY | Holds 30→60 regardless of HDMI refresh. Use this if a client connects without triggering automatic detection. |
| MANUAL | Leaves frame pacing to the main Mode row. Editing Mode, Preset, Generator, Frame gen or Multiplier also selects Manual. |

The launcher polls the console's Remote Play status every two seconds. Smart Auto waits for two positive readings. A disconnect clears the signal and eight seconds without an update expires it. It cannot identify the client, the client monitor or the negotiated stream rate. For a 60 FPS Veyra session, leave client frame generation and 60→30 deduplication off.

On a 120 Hz display, the stream profile keeps HDMI at 120 Hz and spaces 60 presentations across those refreshes. Both fixed refresh and VRR use the same policy. The refresh measurement does not establish VRR status. Relaunch the game after changing HDMI displays so ViceFX measures the new output.

The local hardware test verified the 120 Hz selection and a simulated session signal, including expiry. A real Remote Play connection and a physical 60 Hz display still need testing.

## Why the original build stalled

With PSSR active, the stock ViceFX 1.1.3-test2 startup log reported a TAA image size of `0 x 0 -> 0 x 0`. The allocation check rejected frame generation even though the game was using a separate upscaler.

The PSSR path now reserves a bounded store for FSR 3.1 ×2. It uses the motion and depth images captured before PSSR to size each frame. A 2560×1440 source uses the existing 1920×1080 intermediate buffers. Only the interpolation inputs are reduced. The game keeps its own rendering and presentation settings.

The FSR 3.1 path skips interpolation if the next capture is missing or stale. A change in source dimensions primes the history again. The original TAA path still checks the TAA dimensions at startup.

## Build compatibility

The base is [ViceFX 1.1.3-test2](https://github.com/windystrife/ps5-vicefx/releases/tag/v1.1.3-test2), including the release source diff. The optional `PSSR_ONLY=1` target in `toolchain/fsr4/build-f1-wsl.sh` omits neural upscaling models. Its default target is 01.003.001. It requires the [upstream game and patch tables](technical.md#what-is-tied-to-the-game). The third table controls timecycle effects, which stay disabled when that table is absent. None of the tables are distributed here.

Keep `PSSR_ONLY=1` set when packaging the resident launcher as well. The launcher supplies the optional Remote Play signal. The graphics module owns the HDMI measurement and the menu overrides.

The console test used local compatibility data from the official 1.1.2 release via [RevoFX](https://github.com/revolutionaryA/ps5-revofx). The full test2 map differs. Each of the 223 entries used here also appeared in test2. Only the full frame rate, GPU memory, motion blur and close-game options were tested.

For this PSSR build, read `eng=fsr3`, `gens=1`, `real` and `total` in the status report. Both rates are in hundredths of a frame per second. The upstream `ups=off` field tracks replacement upscalers and can appear with PSSR active. The worker log identifies the game's active upscaler. The `base` and `out` fields may remain zero.

The public source supports `PSSR_GAME_VERSION=01.002.001` for PPSA38500. That build cannot validate 01.003.001. Keep the version checks enabled.

## Pro profile and hardware acceptance

Use PSSR with the game’s Pro preset and default scale. Leave the base preset, 35% override, jitter override, texture bias override and extra sharpening disabled. Keep the stock vignette, dark edges, depth of field and lens flares. Select FSR 3.1, ×2, full frame rate, 120 Hz output and motion blur off. Keep early capture and optical flow enabled. The build leaves user settings under ViceFX control.

Verify the active upscaler and the applied patch list after launch. Check for a fresh frame counter, FSR3 as the active engine, one generated frame per real frame and sustained output above the real frame rate during gameplay. A 120 Hz output mode alone cannot establish that frames were generated. Compare camera pans around hair, foliage and HUD text with generation on and off. Check the first frames after a pause and a resolution change for stale history.

## Local checks

Run from the repository root with the host prerequisites from the test scripts.

```sh
bash native/m3b3/tests/run_pssr_fg_test.sh
bash native/m3b3/tests/run_smart_display_test.sh
bash native/m3b3/tests/run_fg_down_test.sh
bash native/m3b3/tests/run_fg_down_gpu_test.sh
bash native/m3b3/fsr4/tests/run_f5_test.sh
bash native/m3b3/tests/run_menu_test.sh
```

ViceTuner [v2.4.4](https://github.com/HSgod/ViceTuner/tree/12ba5e1b3fe782d8b399f63d06fc7af7dbb3297c) informed the separation of PSSR and TAA. The capture path and shader passes are ViceFX’s own.
