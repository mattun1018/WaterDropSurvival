"""真逆へ倒すと水滴が左右に割れる様子を、4コマの静止画として書き出す（2×2配置）。
split_mechanic_sim.py と同じ式・定数で動かし、指定時刻のフレームを PPM で保存する。
文字と矢印の合成は split_phases.sh（ffmpeg）側で行う。
"""
import math
import sys

NUM_LEDS = 60
NUM_DROPS = 6
ACCEL_GAIN = 30.0
DAMPING = 2.0
REPULSION = 6.0
MIN_DIST = 2.5 * 2 * math.pi / NUM_LEDS
TILT_LPF = 0.15
DROP_SIGMA = 0.90
DROP_EDGE_SHARP = 2.50
DROP_EDGE = (0.0, 24.0, 228.0)
DROP_CENTER = (60.0, 170.0, 255.0)

W = H = 480
CX = CY = H // 2
RING_R = 176
FPS = 30
SUB = 4
DT = 1.0 / (FPS * SUB)
LOOP_HZ = 50.0
FLIP_T = 2.6

# 各コマを切り出す時刻（秒）
SNAP_TIMES = [2.5, 2.9, 3.2, 3.6]

pos = [0.0] * NUM_DROPS
vel = [0.0] * NUM_DROPS
damp = [DAMPING * (0.8 + 0.4 * i / (NUM_DROPS - 1)) for i in range(NUM_DROPS)]
tilt = [0.0, 0.0]

S = 22
GLOW = []
for yy in range(-S, S + 1):
    row = []
    for xx in range(-S, S + 1):
        g = math.exp(-((xx * xx + yy * yy) / 90.0) ** 1.4)
        row.append(g if g >= 0.02 else 0.0)
    GLOW.append(row)


def angle_diff(a, b):
    return (a - b + math.pi) % (2 * math.pi) - math.pi


def step(t):
    tgt = (0.0, 1.0) if t < FLIP_T else (0.0, -1.0)
    k = 1.0 - (1.0 - TILT_LPF) ** (LOOP_HZ * DT)
    tilt[0] += (tgt[0] - tilt[0]) * k
    tilt[1] += (tgt[1] - tilt[1]) * k
    mag = min(math.hypot(*tilt), 1.0)
    lowest = math.atan2(tilt[1], tilt[0])
    acc = [-ACCEL_GAIN * mag * math.sin(angle_diff(p, lowest)) for p in pos]
    for i in range(NUM_DROPS):
        for j in range(NUM_DROPS):
            if i == j:
                continue
            dd = angle_diff(pos[i], pos[j])
            ad = abs(dd)
            if 1e-4 < ad < MIN_DIST:
                acc[i] += REPULSION * math.copysign(1.0, dd) * (MIN_DIST - ad) / MIN_DIST
    for i in range(NUM_DROPS):
        acc[i] -= damp[i] * vel[i]
        vel[i] += acc[i] * DT
        pos[i] = (pos[i] + vel[i] * DT) % (2 * math.pi)
    return lowest


def render(lowest, path):
    buf = [0.0] * (W * H * 3)

    def add(x, y, c):
        if 0 <= x < W and 0 <= y < H:
            o = (y * W + x) * 3
            buf[o] += c[0]
            buf[o + 1] += c[1]
            buf[o + 2] += c[2]

    led = [[0.0, 0.0, 0.0] for _ in range(NUM_LEDS)]
    for p in pos:
        centre = p / (2 * math.pi) * NUM_LEDS
        c0 = math.floor(centre)
        for k in range(-2, 3):
            idx = (c0 + k) % NUM_LEDS
            dl = idx - centre
            dl -= NUM_LEDS * round(dl / NUM_LEDS)
            w = math.exp(-((dl * dl / (2 * DROP_SIGMA ** 2)) ** DROP_EDGE_SHARP))
            if w < 0.02:
                continue
            for ch in range(3):
                led[idx][ch] += (DROP_EDGE[ch] + (DROP_CENTER[ch] - DROP_EDGE[ch]) * w) * w

    for i in range(NUM_LEDS):
        a = i * 2 * math.pi / NUM_LEDS
        x = int(CX + math.cos(a) * RING_R)
        y = int(CY + math.sin(a) * RING_R)
        col = [min(v, 255.0) for v in led[i]]
        if any(col):
            for gy in range(-S, S + 1):
                grow = GLOW[gy + S]
                for gx in range(-S, S + 1):
                    g = grow[gx + S]
                    if g:
                        add(x + gx, y + gy, (col[0] * g, col[1] * g, col[2] * g))
        for dy in range(-2, 3):
            for dx in range(-2, 3):
                add(x + dx, y + dy, (16.0, 22.0, 34.0))

    # 坂の向きを示す先細りの矢印。高い側は細く暗く、低い側ほど太く明るい
    ux, uy = math.cos(lowest), math.sin(lowest)
    px, py = -uy, ux
    tail, base, tip = -128.0, 92.0, 132.0
    for y in range(CY - 140, CY + 141):
        for x in range(CX - 140, CX + 141):
            rx, ry = x - CX, y - CY
            along = rx * ux + ry * uy
            side = abs(rx * px + ry * py)
            if tail <= along <= base:
                u = (along - tail) / (base - tail)
                half = 1.0 + 9.0 * u
            elif base < along <= tip:
                u = 1.0
                half = 22.0 * (tip - along) / (tip - base)
            else:
                continue
            if side <= half:
                lvl = 0.25 + 0.75 * u
                add(x, y, (150.0 * lvl, 160.0 * lvl, 180.0 * lvl))

    with open(path, "wb") as f:
        f.write(b"P6 %d %d 255\n" % (W, H))
        f.write(bytes(min(255, max(0, int(v))) for v in buf))


out_dir = sys.argv[1]
snaps = sorted(SNAP_TIMES)
n = 0
f = 0
while n < len(snaps):
    t = f / FPS
    for _ in range(SUB):
        lowest = step(t)
    if t + 1e-9 >= snaps[n]:
        render(lowest, f"{out_dir}/phase{n + 1}.ppm")
        n += 1
    f += 1
