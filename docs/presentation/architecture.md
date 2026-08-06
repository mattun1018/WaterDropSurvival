# Water Drop Survival — how it works

Material for the Hackster.io project page.
Written in English so it can be pasted into the page and read from the public repo.

## In one sentence

A physical game where you tilt a disc in your hands, six blue drops of light slosh
around a ring of LEDs like water, and a red hunter circles the ring trying to catch them.

## System overview

![System overview](diagrams/01_system.png)

**What this diagram says:** the ring is the display, not the screen. Everything the
player needs to read comes back to them as light through the printed diffuser.

| Element | What it does |
|---|---|
| Player | Tilts the disc; gravity decides where the drops go |
| IMU | Reads the direction of gravity inside the Core2 |
| Game logic | Moves the drops, drives the enemy, detects hits |
| Ring of 60 LEDs | The actual display, driven by one signal wire from Port A |
| White diffuser | A thin white layer printed into the lid; turns 60 dots into flowing light |
| Screen | Deliberately shows only elapsed time and remaining lives |
| Speaker | Plays tones that are synthesised on the device at boot |

## Game flow

![Game flow](diagrams/02_gameflow.png)

Calibration is where the player physically rotates the ring until the light lines up
with the way they tilt the device — there is no on-screen adjustment. During play the
screen deliberately hides every position, so the ring is the only way to see what is
happening.

## Physical stack

![Physical stack](diagrams/03_stack.png)

The lid is held on by magnets, so the whole thing opens without tools.

### The lid is the diffuser

The lid is printed as a **single two-colour print on a Bambu Lab H2C**: a black body
with a thin white ring printed into it. That white section is what diffuses the light —
there is no separate diffuser part to buy or fit.

![Diffuser comparison](diagrams/diffuser_comparison.png)

This choice changed the firmware too. Each drop is drawn as a soft blob spread across
several LEDs, and once light passes through a diffuser the edges of a normal Gaussian
blob smear into each other. Narrowing the blob does not help — a Gaussian keeps the same
tail shape at any width. The blob profile was changed to a **super-Gaussian**, which
holds near-full brightness out to about one LED and then falls away sharply, so a drop
still reads as a distinct object after the light is diffused.

## Technology

| Area | What is used | Why |
|---|---|---|
| Controller | M5Stack Core2 | IMU, screen, speaker and touch in one unit — no extra parts needed |
| Light | 60 x WS2812B ring | Individually addressable, so a drop can sit between two LEDs |
| Wiring | One Grove cable into Port A | Signal on G33, plus 5V and GND. Nothing else to wire |
| Firmware | PlatformIO / Arduino, M5Unified + FastLED | Single file, `src/main.cpp` |
| Enclosure | 3D printed, two-colour lid | The diffuser is part of the print |
| Sound | Synthesised at boot on the device | Bell-like tones instead of beeps |

## Notes

- Positions are held as angles in radians and only converted to LED indices when drawing,
  so a drop can sit between two LEDs and the ring shows it as a smooth in-between glow.
- The enemy's base speed grows linearly with elapsed time, so the game always ends.
- Brightness is limited in firmware because the ring is powered from Port A's 5V rail,
  which supplies less current than a USB port would.

### Not yet documented

These need to be filled in before publishing:

- Magnet size, count and how they are held in the lid and base
- Filament types and print settings for both parts
- Overall diameter, thickness and weight
