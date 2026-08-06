# Hackster.io page — copy source

Paste the body below into the Hackster project story.
Image filenames refer to files in `picture/` and `docs/images/` of this repo;
upload them to Hackster where each one is marked.

- **Cover image:** `picture/waterDropSurvival.png`
- **Video:** https://youtu.be/onYUEfmqdL8

---

## Title

**Water Drop Survival**

## Short description (one line)

Tilt a disc in your hands and six drops of light slosh around a 60-LED ring like water,
while a red hunter circles and tries to catch them.

---

## Story

### A game you read with your hands, not your eyes

> **[VIDEO]** https://youtu.be/onYUEfmqdL8

Water Drop Survival is a physical game built around a single M5Stack Core2 and a ring of
60 LEDs. You hold the disc in both hands and tilt it. Six blue drops of light roll toward
whichever part of the ring is lowest, exactly the way water would. A red hunter roams the
ring on its own, speeding up the longer you last. Touch it and you lose a drop. Lose all
six and the run ends. Your score is simply how long you survived.

> **[IMAGE]** `docs/images/in_hands.jpg` — someone holding and tilting the device

The screen never shows you where anything is. It shows the elapsed time and how many drops
you have left, and nothing else. **The ring in your hands is the display.** That inversion
is the whole point: you are not reading a screen and pressing buttons, you are watching
light move in a physical object and steering it with your body.

---

### What makes this project special

#### The skill in the game was never written as a rule

This is the part I did not design — it emerged.

Each drop is pulled toward the lowest point of the ring by a restoring force,
`-sin(pos - lowest)`. That force is zero in **two** places on a circle: at the bottom,
where a drop settles, and at the point exactly opposite, where a drop is balanced but
unstable.

> **[IMAGE / GIF]** `gif/split_mechanic.gif` — simulated with the firmware's own constants

So when your drops are bunched together and you need to get them to the far side of the
ring, the obvious move — tilt straight across — is the wrong one. The cluster lands on that
unstable point with nothing telling it which way to go. The tiny differences between drops
decide instead: some roll clockwise, some counter-clockwise, and your six lives end up
scattered around the ring with the hunter loose among them.

Rotate the disc instead of flipping it, and the low point sweeps around, carrying the whole
cluster together.

**Turning rather than flipping is the real skill of the game, and it is not a rule
anywhere in the code.** It falls out of six independent objects on a ring obeying the same
equation. That was the moment this stopped being a lighting demo and became a game.

#### The lid *is* the diffuser

> **[IMAGE]** `docs/images/diffuser.jpg` — bare LEDs versus the printed white layer

Bare WS2812Bs read as sixty separate dots. For light to read as *water*, it has to be
diffused. Rather than adding an acrylic ring or a silicone channel, the diffuser is printed
directly into the lid: a **single two-colour print on a Bambu Lab H2C**, black body with a
thin white ring embedded in it. No extra part, no fitting, no gap to get wrong.

> **[IMAGE]** `picture/WSDparts.png` — everything the build is made of

This hardware decision then forced a firmware change. Each drop is drawn as a soft blob
spread over several LEDs, and once light passes through a diffuser those soft edges smear
into each other — a drop stops looking like an object. Narrowing the blob does not fix it,
because a Gaussian keeps the same tail shape at any width; shrinking it just makes a smaller
smear. The blob profile was changed to a **super-Gaussian**, which holds near-full
brightness out to about one LED and then falls off a cliff, so a drop still has a readable
edge after the light is diffused.

Hardware changed the software. That round trip is my favourite thing about this build.

#### One controller doing everything at once

No sensor breakout, no audio module, no external display. The Core2's IMU reads gravity,
its screen shows the score, its speaker plays the sound, and its touch panel is the only
button. The single Grove cable out of Port A carries the LED data.

The sounds are not samples. They are synthesised on the device at boot by adding
individually-decaying harmonics, so the countdown, the hits and the game-over are bell and
marimba tones rather than beeps — about 220 KB of PCM generated in a few tens of
milliseconds and kept in PSRAM.

---

### How it works

> **[IMAGE]** `docs/presentation/diagrams/01_system.png`

The Core2's IMU gives an acceleration vector. Held still, that vector is gravity, so its
horizontal part says which way is downhill. Both axes are low-pass filtered to take the
shake out of a handheld reading, and the direction becomes a single angle:

```c
lowest = atan2f(tiltY, tiltX);            // where "down" is on the ring
mag    = min(hypot(tiltX, tiltY), 1.0f);  // how far it is tilted
```

Every drop is then an independent bead on that ring:

```c
acc  = -ACCEL_GAIN * mag * sinf(angleDiff(pos, lowest));  // pulled downhill
acc += repulsion from any drop closer than 2.5 LEDs;      // they never merge
acc -= damp * vel;                                        // per-drop damping
```

Each drop has its own damping value, so they never move in lockstep. Positions are held as
angles in radians and only converted to LED indices when drawing, which means a drop can
sit *between* two LEDs — and where drops overlap, their light adds on the shared LEDs and
that stretch of the ring gets brighter, the way real drops pool together.

#### Game flow

> **[IMAGE]** `docs/presentation/diagrams/02_gameflow.png`

> **[IMAGE]** `docs/images/ui_screens.jpg` — the five screens

Calibration comes first and has no on-screen adjustment: you physically rotate the ring
until the light matches the way you tilt, which is also where you set LED brightness. After
that it is title, a three-second countdown, play, and the result.

---

### Build instructions

**GitHub repository:** https://github.com/mattun1018/WaterDropSurvival

#### 1. Print the two parts

> **[IMAGE]** `docs/images/cad.jpg`

STL files are in [`models/`](https://github.com/mattun1018/WaterDropSurvival/tree/main/models):
`circleLEDbottom.stl` and `circleLEDtop.stl`. PLA.

**The lid must be printed as a two-colour job.** The white ring is the diffuser. Printed in
a single colour, the whole optical design is gone.

#### 2. Fit the magnets

Eight 6 x 2.5 mm magnets hold the lid to the base, so the device opens with no screws and
no tools. Watch the polarity as you seat them.

#### 3. Wire it

> **[IMAGE]** `docs/images/internals.jpg`

Three wires from Port A to the ring, and nothing else:

| Port A | LED ring |
|---|---|
| **G33** (Core2) / **G1** (CoreS3) | DIN |
| 5V | 5V |
| GND | GND |

Both boards use the SCL-side pin of Port A, so one Grove cable fits either.

#### 4. Flash the firmware

PlatformIO, Arduino framework, all logic in one file:

```sh
pio run -t upload                    # M5Stack Core2 (default)
pio run -e m5stack-cores3 -t upload  # M5Stack CoreS3
```

Brightness is capped in firmware because the ring runs off Port A's 5V rail, which supplies
less current than a USB port. Raise `BRIGHTNESS_MAX` only with an external 5V supply.

#### 5. Calibrate and play

On first boot, tilt the device and rotate the ring until the light lines up with the tilt,
then touch the ring area to start.

---

### Hardware list

> **[IMAGE]** `picture/waterDropSurvival.png`

| Part | Quantity | Note |
|---|---|---|
| M5Stack Core2 | 1 | IMU, screen, speaker and touch — the whole controller |
| WS2812B 60-LED ring | 1 | The display |
| Grove cable | 1 | Port A to the ring |
| Neodymium magnet 6 mm dia x 2.5 mm | 8 | Holds the lid to the base |
| PLA filament, black and white | — | Lid is a two-colour print |

Finished size is 260 x 200 mm including the side grips.

---

### Links

- Repository and STL files: https://github.com/mattun1018/WaterDropSurvival
- Video: https://youtu.be/onYUEfmqdL8
- Technical write-up: [`docs/presentation/architecture.md`](https://github.com/mattun1018/WaterDropSurvival/blob/main/docs/presentation/architecture.md)
