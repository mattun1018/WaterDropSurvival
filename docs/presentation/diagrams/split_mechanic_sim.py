"""水滴が真逆で二手に割れる挙動を、実機と同じ式で再現して可視化する。
定数と運動方程式は src/main.cpp からそのまま写している。
生のRGBフレームを標準出力へ流し、ffmpeg 側で文字を載せる。
"""
import sys
import numpy as np

# --- src/main.cpp と同じ定数 ---
NUM_LEDS = 60
NUM_DROPS = 6
ACCEL_GAIN = 30.0
DAMPING = 2.0
REPULSION = 6.0
MIN_DIST = 2.5 * 2 * np.pi / NUM_LEDS
TILT_LPF = 0.15
DROP_SIGMA = 0.90
DROP_EDGE_SHARP = 2.50
DROP_EDGE = np.array([0, 24, 228], float)
DROP_CENTER = np.array([60, 170, 255], float)

W = H = 480
CX = CY = H // 2
RING_R = 176
FPS = 30
SUB = 4                       # 1フレームあたりの物理ステップ数
DT = 1.0 / (FPS * SUB)
LOOP_HZ = 50.0                # 実機のループ周期。傾きフィルタの効き方を合わせる


def wrap(a):
    return a % (2 * np.pi)


def angle_diff(a, b):
    return (a - b + np.pi) % (2 * np.pi) - np.pi


pos = np.zeros(NUM_DROPS)
vel = np.zeros(NUM_DROPS)
damp = DAMPING * (0.8 + 0.4 * np.arange(NUM_DROPS) / (NUM_DROPS - 1))
tilt = np.array([0.0, 0.0])

# 光の粒。中心が平らで裾が急な超ガウス（拡散板越しでも縁が残る形）
S = 22
yy, xx = np.mgrid[-S:S + 1, -S:S + 1]
glow = np.exp(-((xx * xx + yy * yy) / 90.0) ** 1.4)
glow[glow < 0.02] = 0.0


def target_tilt(t):
    """傾きの台本。真逆へ倒す場面と、回して運ぶ場面を続けて見せる"""
    if t < 2.6:
        return np.array([0.0, 1.0])                 # 画面下が最下点
    if t < 7.4:
        return np.array([0.0, -1.0])                # 真逆へ反転
    ang = -np.pi / 2 + (t - 7.4) * 1.15             # ゆっくり回す
    return np.array([np.cos(ang), np.sin(ang)])


def step(t):
    global tilt, pos, vel
    tgt = target_tilt(t)
    # 実機は毎ループ TILT_LPF を掛ける。物理ステップ数に合わせて係数を換算する
    k = 1.0 - (1.0 - TILT_LPF) ** (LOOP_HZ * DT)
    tilt += (tgt - tilt) * k

    mag = min(float(np.hypot(*tilt)), 1.0)
    lowest = np.arctan2(tilt[1], tilt[0])

    acc = -ACCEL_GAIN * mag * np.sin(angle_diff(pos, lowest))
    for i in range(NUM_DROPS):
        for j in range(NUM_DROPS):
            if i == j:
                continue
            dd = angle_diff(pos[i], pos[j])
            ad = abs(dd)
            if 1e-4 < ad < MIN_DIST:
                acc[i] += REPULSION * np.sign(dd) * (MIN_DIST - ad) / MIN_DIST
    acc -= damp * vel
    vel += acc * DT
    pos[:] = wrap(pos + vel * DT)
    return lowest


def render(lowest):
    buf = np.zeros((H, W, 3), float)

    # LED1個ずつの明るさを実機と同じ加算で求める
    led = np.zeros((NUM_LEDS, 3))
    for p in pos:
        centre = p / (2 * np.pi) * NUM_LEDS
        c0 = int(np.floor(centre))
        for k in range(-2, 3):
            idx = (c0 + k) % NUM_LEDS
            dl = idx - centre
            dl -= NUM_LEDS * round(dl / NUM_LEDS)
            w = np.exp(-((dl * dl / (2 * DROP_SIGMA ** 2)) ** DROP_EDGE_SHARP))
            if w < 0.02:
                continue
            col = DROP_EDGE + (DROP_CENTER - DROP_EDGE) * w
            led[idx] += col * w

    for i in range(NUM_LEDS):
        a = i * 2 * np.pi / NUM_LEDS
        x = int(CX + np.cos(a) * RING_R)
        y = int(CY + np.sin(a) * RING_R)
        base = np.array([16.0, 22.0, 34.0])
        col = np.minimum(led[i], 255.0)
        patch = buf[y - S:y + S + 1, x - S:x + S + 1]
        if patch.shape[:2] != glow.shape:
            continue
        patch += glow[..., None] * col
        buf[y - 2:y + 3, x - 2:x + 3] += base

    # 重力の向きを示す矢印
    for r in range(30, 96):
        x = int(CX + np.cos(lowest) * r)
        y = int(CY + np.sin(lowest) * r)
        buf[y - 2:y + 3, x - 2:x + 3] += np.array([70.0, 78.0, 92.0])

    return np.clip(buf, 0, 255).astype(np.uint8)


DUR = 13.0
out = sys.stdout.buffer
for f in range(int(DUR * FPS)):
    t = f / FPS
    for _ in range(SUB):
        lowest = step(t)
    out.write(render(lowest).tobytes())
out.flush()
