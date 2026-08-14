# Water Drop Survival — how it works

Material for the Hackster.io project page.
Written in English so it can be pasted into the page and read from the public repo.

**Video demo:** https://youtu.be/onYUEfmqdL8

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
| Screen | Deliberately shows elapsed time, lives and enemy speed — never a position |
| Speaker | Plays tones that are synthesised on the device at boot |
| Vibration motor | Core2's built-in motor; jolts on a hit and taps on each screen change (Core2 only) |

## How tilting moves the light

The Core2's IMU gives an acceleration vector. When the device is held still, that vector
is gravity, so its horizontal part tells the firmware which way is downhill. Both axes are
low-pass filtered (`TILT_LPF = 0.15` per loop) to take the shake out of a handheld reading,
and the direction is then a single angle:

```c
lowest = atan2f(tiltY, tiltX);            // where "down" is on the ring
mag    = min(hypot(tiltX, tiltY), 1.0f);  // how far the device is tilted
```

Every drop is an independent bead on that ring, pulled toward `lowest` like a pendulum:

```c
acc  = -ACCEL_GAIN * mag * sinf(angleDiff(pos, lowest));  // restoring force
acc += repulsion from any drop closer than 2.5 LEDs;      // they do not merge
acc -= damp * vel;                                        // per-drop damping
```

Two details matter more than they look:

**The drops are six separate objects, not one bar of light.** Each has its own damping
value (`1.6` to `2.4`), so they never move in lockstep, and a repulsion term keeps them
from collapsing into a single point. Positions are kept as angles in radians and only
converted to LED indices when drawing, so a drop can sit *between* two LEDs. Where drops
overlap, their light is added together on the shared LEDs and that stretch of the ring
gets visibly brighter — the same way real drops of water pool up.

**`sin(pos - lowest)` is zero in two places, not one.** It is zero at the lowest point,
where a drop is stable, and it is also zero at the point exactly opposite, where a drop is
balanced but unstable. That second zero is where the game lives.

### The mechanic this creates

![Split mechanic](diagrams/split_mechanic.gif)

*Simulated with the firmware's own constants and equations.*

Bunch your drops at one point, then flip the device to the exact opposite direction, and
the cluster is sitting right on that unstable point. There is almost no force telling it
which way to go, so the tiny differences between drops decide it: some roll clockwise,
some roll counter-clockwise, and your six lives are suddenly spread around the whole ring
with a red hunter in the middle of them.

Rotate the device instead of flipping it, and the low point sweeps around the ring, so the
whole cluster is carried along together and stays a single mass. **Learning to turn rather
than flip is the skill the game is really asking for**, and it comes entirely out of the
physics — it was never written in as a rule.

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
| Haptics | Core2's built-in vibration motor | You feel a hit in your hands, not just see it — one reason the build is a Core2 |

## Bill of materials

| Part | Detail |
|---|---|
| Controller | M5Stack Core2 — 1 |
| Light | WS2812B 60-LED ring — 1 |
| Wiring | Grove cable into Port A — signal on G33, plus 5V and GND |
| Magnets | 6 mm diameter x 2.5 mm thick — 8, holding the lid to the base |
| Enclosure | 3D printed in PLA. Lid printed in two colours on a Bambu Lab H2C |
| Size | 260 x 200 mm overall, including the side grips |

Printable parts: `circleLEDbottom` and `circleLEDtop`. The lid must be printed as a
two-colour job — the white section is the diffuser, so printing it in a single colour
loses the effect the whole design depends on.

## Notes

- Positions are held as angles in radians and only converted to LED indices when drawing,
  so a drop can sit between two LEDs and the ring shows it as a smooth in-between glow.
- The enemy's base speed grows linearly with elapsed time, so the game always ends.
- Brightness is limited in firmware because the ring is powered from Port A's 5V rail,
  which supplies less current than a USB port would.
