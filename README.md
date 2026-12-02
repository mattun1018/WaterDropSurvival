# Water Drop Survival

A physical game you play by tilting a disc in your hands. Six blue drops of light slosh
around a ring of 60 LEDs like water, and a red hunter circles the ring trying to catch them.
Survive as long as you can.

Built on an M5Stack Core2. [日本語版はこちら](README.ja.md).

![Water Drop Survival](docs/images/hero.jpg)

**Video demo:** https://youtu.be/onYUEfmqdL8

## How it plays

Tilt the disc and gravity pulls the drops toward the lowest point of the ring, exactly the
way water would. The red hunter roams the ring on its own and speeds up the longer you
last. Touching it costs you a drop — and on the Core2 you feel it, a jolt from the built-in
vibration motor straight into your hands. Lose all six and the run is over; your score is
how long you survived.

The screen shows how long you have survived, how many drops are left, and how fast the
hunter has become — never a position. The ring in your hands is the only display that
matters.

![In hands](docs/images/in_hands.jpg)

### The mechanic that makes it a game

![The drops splitting](docs/presentation/diagrams/split_mechanic.gif)

The drops are six independent objects, not one bar of light. Tilting the disc turns the ring
into a landscape with a valley and a hill: the lowest point is the valley floor where drops
settle, and the point directly opposite is the top of the hill, where a drop is balanced but
the smallest nudge sends it rolling down one side or the other.

So if your drops are bunched together and you flip the disc to the opposite direction, the
cluster lands on that unstable point with nothing telling it which way to go — some drops
roll clockwise, some roll counter-clockwise, and your six lives end up scattered around the
ring with the hunter loose among them.

Rotate the disc instead of flipping it and the low point sweeps around, carrying the whole
cluster together. **Turning rather than flipping is the real skill of this game**, and it
exists because the drops are six independent objects on a ring rather than one bar of light
being animated.

## Hardware

| Part | Detail |
|---|---|
| Controller | M5Stack Core2 x 1 |
| Light | WS2812B 60-LED ring x 1 |
| Cable | Grove cable into Port A |
| Magnets | 6 mm diameter x 2.5 mm thick x 8 |
| Enclosure | 3D printed in PLA, two parts |
| Size | 260 x 200 mm overall, including the side grips |

Only the controller and the LED ring are electronics. Everything else is printed.

### Wiring

Three wires from Port A to the ring. Nothing else.

| Port A | Ring |
|---|---|
| **G33** (Core2) / **G1** (CoreS3) | DIN |
| 5V | 5V |
| GND | GND |

Both boards use the SCL-side pin of Port A, so the same Grove cable works on either one.

![Internals](docs/images/internals.jpg)

## The lid is the diffuser

![Bare LEDs versus the printed white layer](docs/images/diffuser.jpg)

The lid is printed as a **single two-colour job on a Bambu Lab H2C** — a black body with a
thin white ring printed into it. That white section is the diffuser. There is no separate
part to buy or fit.

**Print the lid in two colours.** A single-colour lid loses the white layer, and with it
the effect the whole design depends on: bare WS2812Bs read as sixty separate dots, not as
flowing water.

![Parts](docs/images/parts.jpg)

STL files are in [`models/`](models): `circleLEDbottom.stl` and `circleLEDtop.stl`.
For the two-colour lid, open `circleLEDtop_2color.3mf` in Bambu Studio: the black body is
already on filament 1 and the white diffuser ring on filament 2. Other slicers can load
`circleLEDtop_body.stl` and `circleLEDtop_diffuser.stl` together as one multi-part object.
The eight magnets hold the lid to the base, so the whole thing opens without tools.

## Firmware

PlatformIO, Arduino framework. All the logic is in a single file, `src/main.cpp`.

```sh
pio run -t upload                    # M5Stack Core2 (default)
pio run -e m5stack-cores3 -t upload  # M5Stack CoreS3
pio device monitor                   # serial, 115200 baud
```

On first boot the device starts in a calibration screen: tilt it and rotate the ring
physically until the light lines up with the way you tilt. Touch the ring area to continue.
The brightness slider along the bottom of that screen changes the LED brightness live, and
sound and vibration each have an on/off toggle there too.

Brightness is capped in firmware because the ring is powered from Port A's 5V rail, which
supplies less current than a USB port would. Raise `BRIGHTNESS_MAX` only if you add an
external 5V supply.

## How it works

[`docs/presentation/architecture.md`](docs/presentation/architecture.md) covers the system
diagram, how the IMU reading becomes a direction, the drop physics, the game state flow,
and why the light profile had to change once a diffuser was added.

## License

[MIT](LICENSE) — firmware, STL files and documentation alike. Build it, change it, sell it
if you like; just keep the copyright notice.

## Repository layout

```
src/main.cpp        firmware — physics, game, screen, sound
models/             STL files for the two printed parts, plus a two-colour 3MF of the lid
docs/presentation/  system diagrams and the technical write-up
docs/images/        photos used in this README
platformio.ini      two build environments: Core2 and CoreS3
```
