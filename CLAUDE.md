# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

M5Stack CoreS3 / Core2 firmware (PlatformIO / Arduino framework) for a tilt-controlled survival game
on a 60-LED WS2812B ring. Blue "water drop" blobs (the player's lives) flow toward the ring's
lowest point via IMU tilt; a red enemy roams the ring, speeding up over time, and kills drops
on contact. Survival time is the score. All logic lives in `src/main.cpp`.

## Commands

Two build environments; `default_envs = m5stack-cores3`, so bare `pio run` targets CoreS3.

```sh
pio run                                # build (CoreS3)
pio run -t upload                      # flash (CoreS3)
pio run -e m5stack-core2 -t upload     # flash (Core2)
pio device monitor                     # serial monitor (115200 baud)
```

If upload fails with "No serial data received", check the port exists (`pio device list`,
expect `/dev/cu.usbmodem*`) and pass it explicitly: `pio run -t upload --upload-port /dev/cu.usbmodemXXXX`.
Holding the CoreS3 reset button ~3s (until green LED) forces download mode.

There are no tests; verification is done on hardware.

## Architecture notes

`src/main.cpp` is a state machine: `CALIBRATION → READY → COUNTDOWN → PLAYING → GAME_OVER → READY`,
driven from `loop()` with per-state update and render. Touch anywhere advances
CALIBRATION/READY/GAME_OVER states (CoreS3 has no physical buttons — touch only);
on Core2 the A/B/C buttons also work, via `wasTapped()`.

- Physics: each drop is a damped bead on a ring. The accelerometer's horizontal gravity
  component (low-pass filtered into `tiltX`/`tiltY`) gives the "lowest point" angle; drops
  accelerate toward it with `sin(pos - lowest)` restoring force plus pairwise repulsion.
  Positions are radians (0–2π), converted to LED indices only in `addBlob`.
- Enemy: random direction flips and speed wobble at random intervals; base speed grows
  linearly with elapsed time (`ENEMY_BASE_SPEED + ENEMY_ACCEL * elapsed`).
- Collision kills at most one drop per frame, then grants `INVINCIBLE_MS` of blinking
  invincibility so one sweep can't wipe the cluster.
- Sound: no beeps. `buildSfx()` additively synthesises bell/marimba-like PCM clips at
  boot into PSRAM (partial tables `P_BELL`/`P_WOOD`/`P_SOFT`, exponential per-partial
  decay, soft `tanhf` saturation), played with `playSfx(id, pitch)` — `pitch` just scales
  the playback sample rate, which is how the countdown reuses one clip at three pitches.
  Sine generation uses a rotating phasor, not per-sample `sinf`, to keep boot fast.
- Screen: full-frame M5Canvas sprite (320×240, PSRAM). A 16-bit push of that size costs
  ~30 ms on the SPI bus, which blocks `FastLED.show()`, so `renderScreen()` throttles
  per state — 50 ms in CALIBRATION (animated), 100 ms elsewhere (the timer only has
  0.1 s resolution). Raising these rates makes the LED ring stutter.
  During PLAYING the screen intentionally shows only elapsed time, lives, and a
  speed-ramp bar — never drop/enemy positions, so the player must watch the physical
  ring. Colours come from the `COL_*` constants via the `col*()` helpers.
- CALIBRATION also hosts a brightness slider along the bottom of the sprite
  (`SLIDER_*` constants, shared by the renderer and `handleBrightnessSlider()`).
  Touches below `SLIDER_HIT_TOP` drag the slider instead of advancing to READY;
  the runtime value lives in `brightness` and is not persisted across reboots.
- Ring/IMU alignment is done physically by the player in the CALIBRATION state;
  `RING_OFFSET_LED`/`RING_DIR`/`IMU_X_SIGN`/`IMU_Y_SIGN` constants exist as a software
  fallback (X sign is already flipped to match the real device).

## Hardware constraints (do not silently change)

- LED data pin is Port A's **SCL-side** pin — the same physical Grove position on both
  boards: **G1** on CoreS3, **G33** on Core2 (per M5Unified's `_pin_table_i2c_ex_in`,
  whose column order is `In SCL,SDA, EX SCL,SDA`). Selected at compile time by the
  `BOARD_CORE2` / `BOARD_CORES3` flags in `platformio.ini`. The user's wiring depends on it;
  G32 is the SDA side and will not light the ring.
- Power budget: the ring is fed from **Port A's 5V**, which is the PMIC's boost output,
  not USB directly — it sources less than a USB port would. `BRIGHTNESS_DEFAULT = 64`
  (~25%), `BRIGHTNESS_MAX = 96` (the slider's ceiling) and
  `FastLED.setMaxPowerInVoltsAndMilliamps(5, 500)` protect against overcurrent from
  60 WS2812B LEDs (up to ~3.6 A at full white). Only raise these if the user confirms
  an external 5V supply.
- Never set `cfg.output_power = false`. `M5.begin()` passes it to `Power.setExtOutput()`,
  which cuts Port A's 5V; re-enabling it later can be silently vetoed by the PMIC
  (no battery / low battery while on VBUS), leaving the ring permanently dark.
