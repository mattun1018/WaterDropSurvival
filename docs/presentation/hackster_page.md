# Hackster.io page — copy source

Paste the body below into the Hackster project story.
Image filenames refer to files in `picture/` and `docs/images/` of this repo;
upload them to Hackster where each one is marked.

- **Cover image:** `gif/cover_gameplay.gif` (animated gameplay, wide framing with both hands, 1024x560, 14.7 MB)
  - if the cover must be a still image: `picture/cover_gameplay.jpg`
  - product-only alternative: `picture/waterDropSurvival.png`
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
60 LEDs. You hold the disc in both hands and tilt it, and six blue drops of light roll
toward whichever part of the ring is lowest — exactly the way water would.

> **[IMAGE / GIF]** `gif/tilt_flow.gif` — tilting the disc, the light pours

A red hunter roams the ring on its own, speeding up the longer you last. Touch it and you
lose a drop. Lose all six and the run ends. Your score is simply how long you survived.

> **[IMAGE / GIF]** `gif/chase.gif` — the hunter closing in on the drops

> **[IMAGE]** `docs/images/in_hands.jpg` — someone holding and tilting the device

The screen never shows you where anything is. It shows how long you have survived, how many
drops you have left, and how fast the hunter has become — and nothing more than that.
**The ring in your hands is the display.** That inversion is the whole point: you are not
reading a screen and pressing buttons, you are watching light move in a physical object and
steering it with your body.

---

### What makes this project special

#### Six separate drops, not one blob of light

The drops are simulated as six independent objects. Each one is pulled toward whatever part
of the ring is lowest, each has its own drag, and each pushes away from its neighbours so
they never merge into a single mass. That choice is what gives the game its depth.

Tilting the disc turns the ring into a landscape with a valley and a hill. The lowest point
is the valley floor, where drops gather and settle. The point directly opposite is the top
of the hill. A drop sitting exactly on that peak is balanced, pulled neither way — but the
smallest nudge sends it rolling down one side or the other.

> **[IMAGE / GIF]** `gif/split_mechanic.gif`

So when your drops are bunched together and you want them on the far side of the ring, the
obvious move — **tilt straight to the opposite side** — backfires. The cluster lands right
on top of that hill with nothing to decide which way it should roll. The small differences
between the drops decide instead: some roll clockwise, some counter-clockwise, and your six
lives end up scattered around the ring with the hunter loose among them.

Rotate the disc instead of flipping it, and the low point sweeps around the ring, carrying
the whole cluster together.

**Turning rather than flipping is the real skill of this game**, and it exists because the
drops are six independent objects on a ring rather than one bar of light being animated.

#### The lid *is* the diffuser

> **[IMAGE]** `docs/images/diffuser.jpg` — bare LEDs versus the printed white layer

Bare WS2812Bs read as sixty separate dots. For light to read as *water*, it has to be
diffused. Rather than adding an acrylic ring or a silicone channel, the diffuser is printed
directly into the lid: a **single two-colour print on a Bambu Lab H2C**, black body with a
thin white ring embedded in it. No extra part, no fitting, no gap to get wrong.

> **[IMAGE]** `picture/WSDparts.png` — everything the build is made of

This hardware decision changed the firmware too. Each drop is drawn as a soft glow spread
over several LEDs, and once that light passes through a diffuser the soft edges smear into
each other — a drop stops looking like an object. Making the glow smaller does not help; it
just becomes a smaller smear. The fix was to reshape it so each drop stays at nearly full
brightness across its core and then falls away sharply at the edge. That shape survives the
diffusion, and every drop stays readable as a distinct thing.

Hardware changed the software. That round trip is my favourite part of this build.

#### A lid that stays on while you shake it

> **[IMAGE / GIF]** `gif/magnet_attach_small.gif`

Playing this game means tilting, turning and shaking the disc for as long as you can last.
The lid has to survive all of that — and still come off in a second when you want to reach
the electronics inside.

Eight magnets embedded in the lid and the base do both jobs. There are no screws, no clips
and no tools involved: the lid drops into place, pulls itself down and holds through the
roughest play, and lifts straight off when you want it to.

#### One controller doing everything at once

No sensor breakout, no audio module, no external display. The Core2's IMU reads gravity,
its screen shows the score, its speaker plays the sound, and its touch panel is the only
button. A single Grove cable out of Port A carries the LED data.

The Core2 also has a **vibration motor built in**, and that is a real reason the build is a
Core2 specifically. Every time the enemy takes a drop, the motor puts a jolt straight into
your palms — losing a life is something you *feel*, not only see and hear, which is exactly
what a game you read with your hands should do. The same motor gives every screen a light
tap as it changes. Both the sound and the vibration can be switched off on the calibration
screen.

The sound is original too. The countdown, the hits and the game over are bell and marimba
tones rather than beeps.

---

### How it works

> **[IMAGE]** `docs/presentation/diagrams/01_system.png`

The Core2's IMU reads gravity, so the firmware always knows which way is down. Each drop is
then treated as an independent bead on the ring: pulled toward the lowest point, slowed by
its own drag, and pushed apart from its neighbours so two drops never collapse into one.

Because every drop has slightly different drag, they never move in lockstep. Positions are
held as angles rather than LED numbers, so a drop can sit *between* two LEDs — and where
drops overlap, their light adds together and that stretch of the ring gets brighter, the way
real drops pool.

The red hunter runs on the same ring, changing direction at random intervals and getting
faster the longer the run lasts, so every game ends eventually.

#### The five screens

> **[IMAGE]** `docs/images/ui_screens.jpg`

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
no tools.

#### 3. Wire it

> **[IMAGE]** `docs/images/internals.jpg`

Three wires from Port A to the ring, and nothing else:

- **G33** (Core2) / **G1** (CoreS3)  →  **DIN**
- **5V**  →  **5V**
- **GND**  →  **GND**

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

- **M5Stack Core2** x 1 — IMU, screen, speaker and touch: the whole controller
- **WS2812B 60-LED ring** x 1 — the display
- **Grove cable** x 1 — Port A to the ring
- **Neodymium magnet, 6 mm diameter x 2.5 mm thick** x 8 — holds the lid to the base
- **PLA filament, black and white** — the lid is a two-colour print

Finished size is 260 x 200 mm including the side grips.

---

### License

MIT — the firmware, the STL files and the documentation. Build it, change it, sell it if you like; just keep the copyright notice.

### Links

- Repository and STL files: https://github.com/mattun1018/WaterDropSurvival
- Video: https://youtu.be/onYUEfmqdL8
- Technical write-up: [`docs/presentation/architecture.md`](https://github.com/mattun1018/WaterDropSurvival/blob/main/docs/presentation/architecture.md)
