// M5Stack CoreS3 + WS2812B 60連リング 水滴サバイバルゲーム
//
// 本体を傾けて青い水滴たちを操作し、リングを動き回る赤い敵から逃げ続ける。
// 敵に当たると水滴が1つ減り、全滅でゲームオーバー。生存秒数を競う。
//
// 画面遷移: 起動 → CALIBRATION（水滴を流して向きを物理調整）→ READY（タイトル）
//           → COUNTDOWN → PLAYING → GAME_OVER → タッチでREADYへ
// LED信号線: Port A の SCL 側（CoreS3: G1 / Core2: G33）

#include <M5Unified.h>
#include <FastLED.h>
#include <esp_heap_caps.h>

// ===================== ボード別設定 =====================
// FastLEDはピン番号をテンプレート引数に取るためコンパイル時に確定させる。
// どちらも Port A の SCL 側（Groveコネクタの同じ位置）なので、ケーブルは挿し替えるだけでよい。
#if defined(BOARD_CORE2)
constexpr int LED_PIN = 33;  // M5Stack Core2 Port A G33 (SCL)
#else
constexpr int LED_PIN = 1;   // M5Stack CoreS3 Port A G1 (SCL)
#endif

// ===================== LED 設定 =====================
constexpr int     NUM_LEDS   = 60;
// 輝度はキャリブレーション画面のスライダーで変更する（再起動すると既定値に戻る）。
// 上限はPort Aの5V出力から取れる電流を保守的に見た値。外部5V電源なら上げてよい。
constexpr uint8_t BRIGHTNESS_MIN     = 8;
constexpr uint8_t BRIGHTNESS_MAX     = 96;
constexpr uint8_t BRIGHTNESS_DEFAULT = 64;
uint8_t brightness = BRIGHTNESS_DEFAULT;

// ===================== リング取り付け向きの調整 =====================
// 向き合わせはキャリブレーション画面で本体・リングを物理的に回して行う
constexpr float RING_OFFSET_LED = NUM_LEDS / 2.0f;  // 180度ずらす
constexpr int   RING_DIR        = +1;

// IMU軸の符号（左右・前後の反応が実物と逆のとき反転する）
// M5Unifiedがボード差を吸収するため CoreS3 / Core2 とも同じ符号で動く想定。
// Core2で左右または前後が逆に感じたらこの符号を反転する。
constexpr float IMU_X_SIGN = -1.0f;  // 左右が逆だったため反転済み
constexpr float IMU_Y_SIGN = +1.0f;

// ===================== 水滴の物理 =====================
constexpr int   NUM_DROPS  = 6;
constexpr float ACCEL_GAIN = 30.0f;  // 傾き1gあたりの角加速度 [rad/s^2]
constexpr float DAMPING    = 2.0f;   // 速度減衰の基準値 [1/s]
constexpr float REPULSION  = 6.0f;   // 水滴同士の反発の強さ
constexpr float MIN_DIST   = 2.5f * TWO_PI / NUM_LEDS;
constexpr float TILT_LPF   = 0.15f;
// 光点の形。SIGMA が幅、EDGE_SHARP が縁の立ち方（1でガウス分布）。
// 拡散板を使うと裾が伸びて縁が曖昧になるので、平頂・急峻の超ガウスにしてある
constexpr float DROP_SIGMA      = 0.90f;
constexpr float DROP_EDGE_SHARP = 2.50f;

// ===================== ゲーム設定 =====================
constexpr float    ENEMY_BASE_SPEED = 1.0f;   // 敵の初期速度 [rad/s]（1周約6秒）
constexpr float    ENEMY_ACCEL      = 0.05f;  // 経過1秒あたりの加速 [rad/s]
constexpr float    HIT_DIST         = 1.2f * TWO_PI / NUM_LEDS;  // 当たり判定の角距離
constexpr uint32_t INVINCIBLE_MS    = 1200;   // 被弾後の無敵時間
constexpr uint32_t START_GRACE_MS   = 800;    // 開始直後の無敵時間
constexpr uint32_t COUNTDOWN_MS     = 3000;   // カウントダウンの長さ

// ===================== 色 =====================
const CRGB DROP_EDGE    = CRGB(0, 24, 228);
const CRGB DROP_CENTER  = CRGB(60, 170, 255);
const CRGB ENEMY_EDGE   = CRGB(120, 0, 0);
const CRGB ENEMY_CENTER = CRGB(255, 20, 0);

CRGB leds[NUM_LEDS];

// ===================== 効果音 =====================
// 矩形波のビープではなく、倍音を個別に減衰させて重ねた鐘・木琴寄りの音を実行時に合成する。
// 起動時に一度だけPCMを作ってPSRAMへ置き、以降は playRaw で鳴らすだけ。
constexpr uint32_t SFX_RATE   = 22050;
constexpr uint8_t  SFX_VOLUME = 72;  // 控えめ。上げると歪んで安っぽくなる

struct Partial {
  float ratio;  // 基音に対する周波数比
  float amp;
  float decay;  // 減衰の速さ [1/s]
};

// 整数比から僅かにずらすと金属的な響きになる
const Partial P_BELL[] = {
  {1.00f, 1.00f, 2.6f}, {2.01f, 0.42f, 3.4f}, {2.99f, 0.22f, 4.6f},
  {4.21f, 0.12f, 6.0f}, {5.43f, 0.06f, 8.0f},
};
// 第4倍音が強い木質の響き
const Partial P_WOOD[] = {
  {1.00f, 1.00f, 8.0f}, {3.94f, 0.28f, 13.0f}, {9.20f, 0.06f, 22.0f},
};
// 低く柔らかい響き
const Partial P_SOFT[] = {
  {1.00f, 1.00f, 2.4f}, {2.00f, 0.26f, 3.2f}, {3.00f, 0.08f, 4.4f},
};
// 撥で叩いた瞬間の成分。速く減衰するので耳に痛くならず、存在感だけが出る
const Partial P_STRIKE[] = {
  {1.00f, 1.00f, 14.0f}, {2.00f, 0.70f, 18.0f}, {3.00f, 0.50f, 22.0f},
  {4.00f, 0.35f, 26.0f}, {6.00f, 0.20f, 32.0f}, {8.00f, 0.12f, 40.0f},
};
// 胴鳴り。P_SOFT より倍音を厚くして、小さなスピーカーでも痩せないようにする
const Partial P_BODY[] = {
  {1.00f, 1.00f, 2.2f}, {2.00f, 0.55f, 2.8f}, {3.00f, 0.35f, 3.6f},
  {4.00f, 0.20f, 4.6f}, {5.00f, 0.12f, 6.0f},
};

enum SfxId : uint8_t { SFX_TAP, SFX_TICK, SFX_START, SFX_HIT, SFX_OVER, SFX_BEST, SFX_NUM };

// ===================== 触覚（振動）=====================
// Core2 のみモーターが鳴る。setVibration は CoreS3 では何もしない no-op なので無条件で呼べる。
// level は 0-255（255 で最大の 3540mV）。モーターは立ち上がりが遅いので、
// 体感を上げるには level だけでなくパルス長も効く。
constexpr uint8_t  VIBE_TRANSITION = 200;  // 画面遷移の一発
constexpr uint32_t VIBE_TRANS_MS   = 60;
constexpr uint8_t  VIBE_HIT        = 255;  // 被弾の強い一発
constexpr uint32_t VIBE_HIT_MS     = 160;
constexpr uint8_t  VIBE_OVER       = 255;  // ゲームオーバー
constexpr uint32_t VIBE_OVER_MS    = 300;

struct SfxClip {
  int16_t* data = nullptr;
  size_t   len  = 0;
};
SfxClip sfx[SFX_NUM];

// ===================== 画面表示 =====================
// スプライトは画面全面。320x240を16bitで転送すると1枚あたり約30msかかるため、
// 更新頻度は状態ごとに変える（プレイ中は表示が0.1秒刻みなので10fpsで足りる）。
// ここをケチらないとLEDリングの更新が転送待ちで途切れる。
M5Canvas canvas(&M5.Display);
constexpr int SCR_W = 320;
constexpr int SCR_H = 240;
int scrX = 0, scrY = 0;

// 配色。暗い紺をベースに、水滴のシアンと敵の赤だけを効かせる
constexpr uint8_t COL_ACCENT_R = 72,  COL_ACCENT_G = 188, COL_ACCENT_B = 255;
constexpr uint8_t COL_DEEP_R   = 0,   COL_DEEP_G   = 90,  COL_DEEP_B   = 190;
constexpr uint8_t COL_TEXT_R   = 236, COL_TEXT_G   = 243, COL_TEXT_B   = 255;
constexpr uint8_t COL_SUB_R    = 116, COL_SUB_G    = 136, COL_SUB_B    = 164;
constexpr uint8_t COL_DANGER_R = 255, COL_DANGER_G = 82,  COL_DANGER_B = 62;

// キャリブレーション画面の輝度スライダー（スプライト内座標）。
// 描画と当たり判定で共有するのでここに置く。
constexpr int SLIDER_X0      = 62;
constexpr int SLIDER_X1      = SCR_W - 62;
constexpr int SLIDER_Y       = 220;
constexpr int SLIDER_HIT_TOP = 190;  // これより下へのタッチはスライダー操作とみなす

// キャリブレーション画面の音/振動トグル（スプライト内座標）。リング左右の余白に置く。
// この y 帯かつ左右いずれかの半幅に入るタッチはトグル操作とみなし、画面を進めない。
constexpr int TOG_Y_TOP    = 88;
constexpr int TOG_Y_BOT    = 144;
constexpr int TOG_Y_CENTER = 116;  // 描画の縦中心（リング中心と揃える）
constexpr int TOG_SOUND_CX = 52;
constexpr int TOG_VIBE_CX  = 268;
constexpr int TOG_HALF     = 40;   // 当たり判定の左右半幅

// ===================== 状態 =====================
struct Drop {
  float pos;   // リング上の角度 [rad]
  float vel;   // 角速度 [rad/s]
  float damp;  // 減衰係数（個体差あり）
  bool  alive;
};
Drop drops[NUM_DROPS];

struct Enemy {
  float    pos;
  float    dir;        // +1 / -1
  float    speedMul;   // ランダムな速度ゆらぎ
  uint32_t nextTurnMs; // 次に挙動を変える時刻
};
Enemy enemy;

enum class GameState { CALIBRATION, READY, COUNTDOWN, PLAYING, GAME_OVER };
GameState state = GameState::CALIBRATION;

float    tiltX = 0.0f, tiltY = 0.0f;
int      aliveCount = NUM_DROPS;
uint32_t countdownEndMs = 0;
uint32_t gameStartMs = 0;
uint32_t gameOverMs = 0;
uint32_t invincibleUntilMs = 0;
float    survivedSec = 0.0f;
float    bestSec = 0.0f;

int      lastCountTick = 0;      // カウントダウンの読み上げ済み数字
uint32_t bestFanfareMs = 0;      // 自己ベスト演出を鳴らす時刻（0なら予約なし）
bool     lastWasBest   = false;  // 直前のゲームがベスト更新だったか（結果画面の表示用）

// 設定（キャリブレーション画面のトグルで切り替え。再起動で既定へ戻る）
bool      soundOn = true;
bool      vibeOn  = true;
uint32_t  vibeUntilMs = 0;                          // 振動停止予定時刻（0なら停止中）
GameState prevState   = GameState::CALIBRATION;     // 遷移検出用（前フレームの状態）

// ===================== 効果音の合成 =====================

void* sfxAlloc(size_t bytes) {
  void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  if (!p) p = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
  return p;
}

// 1音を加算合成する。正弦波は位相回転で作る（毎サンプル sinf/expf を呼ぶと
// 起動時の合成に数秒かかるため）
// endFreq に 0 以外を渡すと、音程が freq から endFreq へ指数的に滑り落ちる（グライド）
void sfxAddNote(float* buf, size_t bufLen, float startSec, float durSec,
                float freq, float gain, float attackSec,
                const Partial* parts, size_t nParts, float decayMul = 1.0f,
                float endFreq = 0.0f) {
  size_t i0 = (size_t)(startSec * SFX_RATE);
  size_t i1 = i0 + (size_t)(durSec * SFX_RATE);
  if (i1 > bufLen) i1 = bufLen;
  if (i0 >= i1) return;

  const float dt        = 1.0f / SFX_RATE;
  const float invAttack = attackSec > 0.0f ? 1.0f / attackSec : 0.0f;
  const bool  glide     = (endFreq > 0.0f && endFreq != freq);
  const float glideSpan = glide ? endFreq / freq : 1.0f;
  const float topFreq   = glide && endFreq > freq ? endFreq : freq;
  const float invLen    = 1.0f / (float)(i1 - i0);

  for (size_t p = 0; p < nParts; ++p) {
    if (TWO_PI * topFreq * parts[p].ratio * dt >= PI) continue;  // 折り返す倍音は捨てる

    float cw = cosf(TWO_PI * freq * parts[p].ratio * dt);
    float sw = sinf(TWO_PI * freq * parts[p].ratio * dt);
    const float ed = expf(-parts[p].decay * decayMul * dt);
    const float a  = gain * parts[p].amp;
    float s = 0.0f, c = 1.0f, e = 1.0f;

    for (size_t i = i0; i < i1; ++i) {
      const size_t n = i - i0;
      float t   = n * dt;
      float env = (invAttack > 0.0f && t < attackSec) ? t * invAttack : 1.0f;
      buf[i] += a * e * s * env;

      float ns = s * cw + c * sw;
      c = c * cw - s * sw;
      s = ns;
      e *= ed;
      if ((n & 1023) == 1023) {  // 位相回転で生じる振幅ドリフトを補正
        float m = 1.5f - 0.5f * (s * s + c * c);
        s *= m;
        c *= m;
      }
      if (glide && (n & 63) == 63) {  // 回転角を今の音程に更新する
        float w = TWO_PI * freq * powf(glideSpan, (n + 1) * invLen)
                * parts[p].ratio * dt;
        cw = cosf(w);
        sw = sinf(w);
      }
    }
  }
}

void sfxStore(SfxId id, const float* buf, size_t len) {
  int16_t* out = (int16_t*)sfxAlloc(len * sizeof(int16_t));
  if (!out) return;
  for (size_t i = 0; i < len; ++i) {
    // 硬いクリップは歪んで安っぽく聞こえるので緩やかに飽和させる
    out[i] = (int16_t)(tanhf(buf[i] * 1.1f) * 20000.0f);
  }
  sfx[id].data = out;
  sfx[id].len  = len;
}

void buildSfx() {
  constexpr float MAX_SEC = 2.5f;
  const size_t maxLen = (size_t)(MAX_SEC * SFX_RATE);
  float* tmp = (float*)sfxAlloc(maxLen * sizeof(float));
  if (!tmp) return;

  size_t len;

  // タップ：木琴のような短い一音
  len = (size_t)(0.25f * SFX_RATE);
  memset(tmp, 0, len * sizeof(float));
  sfxAddNote(tmp, len, 0.00f, 0.25f,  784.00f, 0.45f, 0.003f, P_WOOD, 3);
  sfxAddNote(tmp, len, 0.00f, 0.25f, 1174.66f, 0.10f, 0.003f, P_WOOD, 3);
  sfxStore(SFX_TAP, tmp, len);

  // カウントダウン：鐘。数字ごとに再生レートを変えて音程を上げる
  len = (size_t)(0.42f * SFX_RATE);
  memset(tmp, 0, len * sizeof(float));
  sfxAddNote(tmp, len, 0.00f, 0.42f, 587.33f, 0.38f, 0.005f, P_BELL, 5);
  sfxAddNote(tmp, len, 0.00f, 0.42f, 293.66f, 0.12f, 0.005f, P_BELL, 5, 0.8f);
  sfxStore(SFX_TICK, tmp, len);

  // 開始：Aメジャーを少しずらして重ねた和音。立ち上がりを緩くして柔らかく
  len = (size_t)(0.95f * SFX_RATE);
  memset(tmp, 0, len * sizeof(float));
  sfxAddNote(tmp, len, 0.00f, 0.95f, 220.00f, 0.24f, 0.040f, P_BELL, 5, 0.55f);
  sfxAddNote(tmp, len, 0.05f, 0.90f, 329.63f, 0.21f, 0.040f, P_BELL, 5, 0.55f);
  sfxAddNote(tmp, len, 0.10f, 0.85f, 440.00f, 0.18f, 0.040f, P_BELL, 5, 0.60f);
  sfxAddNote(tmp, len, 0.15f, 0.80f, 554.37f, 0.13f, 0.040f, P_BELL, 5, 0.70f);
  sfxStore(SFX_START, tmp, len);

  // 被弾：叩いた瞬間の成分＋急降下グライド。頭に半音のぶつかりを一瞬だけ乗せる。
  // 小型スピーカーが鳴る帯域（300Hz以上）に主成分を置かないと痩せて聞こえない
  len = (size_t)(0.55f * SFX_RATE);
  memset(tmp, 0, len * sizeof(float));
  sfxAddNote(tmp, len, 0.00f, 0.18f, 659.25f, 0.46f, 0.001f, P_STRIKE, 6, 1.0f, 329.63f);
  sfxAddNote(tmp, len, 0.00f, 0.07f, 698.46f, 0.20f, 0.001f, P_STRIKE, 6, 1.6f);
  sfxAddNote(tmp, len, 0.01f, 0.48f, 329.63f, 0.40f, 0.004f, P_BODY, 5, 1.8f, 293.66f);
  sfxAddNote(tmp, len, 0.01f, 0.36f, 164.81f, 0.26f, 0.004f, P_BODY, 5, 2.2f);
  sfxStore(SFX_HIT, tmp, len);

  // ゲームオーバー：C5-A4-F4 と下降し、最後の E4 を鳴らしながら B3 まで沈ませる。
  // 各音に打撃成分を重ねて輪郭を出し、最後に増四度の A♯3 をぶつけて不穏さを残す
  len = (size_t)(2.30f * SFX_RATE);
  memset(tmp, 0, len * sizeof(float));
  sfxAddNote(tmp, len, 0.00f, 0.22f, 523.25f, 0.38f, 0.002f, P_STRIKE, 6, 1.2f);
  sfxAddNote(tmp, len, 0.00f, 0.55f, 523.25f, 0.32f, 0.006f, P_BODY,   5, 2.0f);
  sfxAddNote(tmp, len, 0.30f, 0.22f, 440.00f, 0.38f, 0.002f, P_STRIKE, 6, 1.2f);
  sfxAddNote(tmp, len, 0.30f, 0.55f, 440.00f, 0.32f, 0.006f, P_BODY,   5, 2.0f);
  sfxAddNote(tmp, len, 0.60f, 0.24f, 349.23f, 0.40f, 0.002f, P_STRIKE, 6, 1.2f);
  sfxAddNote(tmp, len, 0.60f, 0.60f, 349.23f, 0.34f, 0.006f, P_BODY,   5, 2.0f);
  sfxAddNote(tmp, len, 0.95f, 0.26f, 329.63f, 0.40f, 0.002f, P_STRIKE, 6, 1.2f);
  sfxAddNote(tmp, len, 0.95f, 1.30f, 329.63f, 0.48f, 0.008f, P_BODY,   5, 0.80f, 246.94f);
  sfxAddNote(tmp, len, 0.95f, 1.05f, 233.08f, 0.24f, 0.008f, P_BODY,   5, 1.00f);
  sfxStore(SFX_OVER, tmp, len);

  // 自己ベスト：Dメジャーの上昇アルペジオ
  len = (size_t)(1.25f * SFX_RATE);
  memset(tmp, 0, len * sizeof(float));
  sfxAddNote(tmp, len, 0.00f, 1.20f,  587.33f, 0.20f, 0.008f, P_BELL, 5, 0.8f);
  sfxAddNote(tmp, len, 0.13f, 1.05f,  739.99f, 0.19f, 0.008f, P_BELL, 5, 0.8f);
  sfxAddNote(tmp, len, 0.26f, 0.92f,  880.00f, 0.18f, 0.008f, P_BELL, 5, 0.8f);
  sfxAddNote(tmp, len, 0.39f, 0.85f, 1174.66f, 0.15f, 0.008f, P_BELL, 5, 0.8f);
  sfxStore(SFX_BEST, tmp, len);

  heap_caps_free(tmp);
}

// pitch は再生レートの倍率。1.0 で合成時のまま
void playSfx(SfxId id, float pitch = 1.0f) {
  if (!soundOn || !sfx[id].data) return;
  M5.Speaker.playRaw(sfx[id].data, sfx[id].len, (uint32_t)(SFX_RATE * pitch),
                     false, 1, -1, false);
}

// 振動を level(0-255) で ms ミリ秒だけ鳴らす。停止は loop() が時刻で行う（非ブロッキング）。
// 既に鳴っている振動より短くはしない（被弾の直後にゲームオーバー遷移が重なっても痩せない）。
void vibrate(uint8_t level, uint32_t ms) {
  if (!vibeOn || level == 0) return;
  M5.Power.setVibration(level);
  uint32_t until = millis() + ms;
  if (until > vibeUntilMs) vibeUntilMs = until;
}

float wrapAngle(float a) {
  a = fmodf(a, TWO_PI);
  return a < 0 ? a + TWO_PI : a;
}

float angleDiff(float a, float b) {
  float d = fmodf(a - b + PI, TWO_PI);
  if (d < 0) d += TWO_PI;
  return d - PI;
}

void resetDrops(float aroundAngle, float spacing) {
  for (int i = 0; i < NUM_DROPS; ++i) {
    drops[i].pos   = wrapAngle(aroundAngle + (i - (NUM_DROPS - 1) * 0.5f) * spacing);
    drops[i].vel   = 0.0f;
    drops[i].damp  = DAMPING * (0.8f + 0.4f * i / (NUM_DROPS - 1));
    drops[i].alive = true;
  }
  aliveCount = NUM_DROPS;
}

void enterReady() {
  resetDrops(0.0f, TWO_PI / NUM_DROPS);  // リング全体に等間隔
  bestFanfareMs = 0;                     // 予約が残っていたら取り消す
  state = GameState::READY;
}

void startCountdown() {
  uint32_t now = millis();

  enemy.pos        = random(0, 628) / 100.0f;
  enemy.dir        = random(2) ? 1.0f : -1.0f;
  enemy.speedMul   = 1.0f;
  enemy.nextTurnMs = now + COUNTDOWN_MS + random(800, 2000);

  // 水滴は敵の反対側にまとめて出現。カウントダウン中に体勢を整えられる
  resetDrops(enemy.pos + PI, 0.25f);

  countdownEndMs = now + COUNTDOWN_MS;
  lastCountTick  = 0;  // 最初の読み上げを鳴らすためリセット
  state          = GameState::COUNTDOWN;
}

void startGame() {
  uint32_t now = millis();
  gameStartMs       = now;
  invincibleUntilMs = now + START_GRACE_MS;
  state             = GameState::PLAYING;
  playSfx(SFX_START);
}

// 残り時間を秒に切り上げた表示用の数字。描画と効果音で同じ値を使う
int countdownNumber(uint32_t now) {
  uint32_t remainMs = countdownEndMs > now ? countdownEndMs - now : 0;
  return (int)((remainMs + 999) / 1000);
}

void setup() {
  // output_power は既定(true)のまま触らない。false にすると M5.begin が Port A の5Vを
  // 明示的に切るが、再投入は PMIC 側の保護判定（電池なし/残量低下＋VBUS給電）で
  // 握り潰されることがあり、5Vが二度と入らずLEDが全く光らなくなる。
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;  // 既定は0でSerialが初期化されないため、診断ログ用に有効化
  M5.begin(cfg);
  randomSeed(esp_random());

  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(brightness);
  // 給電元はPort Aの5V（AXP192経由の昇圧出力）。USB直結より取れる電流が少ないので
  // 上限を絞る。ここを超えそうな描画はFastLEDが自動で減光する。
  FastLED.setMaxPowerInVoltsAndMilliamps(5, 500);

  // 5Vが入っていなければ投入を試みる（ONにするだけでOFFにはしない）
  if (!M5.Power.getExtOutput()) {
    M5.Power.setExtOutput(true);
    delay(20);
  }
  Serial.printf("board=%d ledPin=%d extOutput=%d\n",
                (int)M5.getBoard(), LED_PIN, (int)M5.Power.getExtOutput());

  // WS2812Bは電源投入直後ランダムなデータで光るので、できるだけ早く消灯フレームを送る
  FastLED.clear(true);
  delay(5);
  FastLED.clear(true);

  // 全LED点灯チェックを兼ねた起動ワイプ（1周させて全部点くか確認できる）
  for (int i = 0; i < NUM_LEDS; ++i) {
    leds[i] = CRGB(0, 80, 160);
    FastLED.show();
    delay(15);
  }
  delay(300);
  FastLED.clear(true);

  M5.Speaker.setVolume(SFX_VOLUME);
  buildSfx();  // 起動ワイプの裏ではなくここで一括合成（数十ms程度）
  Serial.printf("sfx tap=%u tick=%u start=%u hit=%u over=%u best=%u\n",
                (unsigned)sfx[SFX_TAP].len,   (unsigned)sfx[SFX_TICK].len,
                (unsigned)sfx[SFX_START].len, (unsigned)sfx[SFX_HIT].len,
                (unsigned)sfx[SFX_OVER].len,  (unsigned)sfx[SFX_BEST].len);

  M5.Display.fillScreen(TFT_BLACK);
  canvas.setColorDepth(16);
  canvas.createSprite(SCR_W, SCR_H);
  scrX = (M5.Display.width() - SCR_W) / 2;
  scrY = (M5.Display.height() - SCR_H) / 2;

  resetDrops(0.0f, TWO_PI / NUM_DROPS);
  state = GameState::CALIBRATION;
}

void updateTilt() {
  float ax, ay, az;
  if (M5.Imu.getAccel(&ax, &ay, &az)) {
    tiltX += (ax * IMU_X_SIGN - tiltX) * TILT_LPF;
    tiltY += (ay * IMU_Y_SIGN - tiltY) * TILT_LPF;
  }
}

void updateDrops(float dt) {
  float mag = sqrtf(tiltX * tiltX + tiltY * tiltY);
  if (mag > 1.0f) mag = 1.0f;
  float lowest = atan2f(tiltY, tiltX);

  for (int i = 0; i < NUM_DROPS; ++i) {
    Drop& d = drops[i];
    if (!d.alive) continue;

    float acc = -ACCEL_GAIN * mag * sinf(angleDiff(d.pos, lowest));

    for (int j = 0; j < NUM_DROPS; ++j) {
      if (j == i || !drops[j].alive) continue;
      float dd = angleDiff(d.pos, drops[j].pos);
      float ad = fabsf(dd);
      if (ad < MIN_DIST && ad > 1e-4f) {
        acc += REPULSION * (dd > 0 ? 1.0f : -1.0f) * (MIN_DIST - ad) / MIN_DIST;
      }
    }

    acc -= d.damp * d.vel;
    d.vel += acc * dt;
    d.pos = wrapAngle(d.pos + d.vel * dt);
  }
}

void updateEnemy(float dt, float elapsedSec) {
  uint32_t now = millis();
  if (now >= enemy.nextTurnMs) {
    if (random(100) < 50) enemy.dir = -enemy.dir;      // 気まぐれに反転
    enemy.speedMul   = random(70, 131) / 100.0f;       // 速度もゆらぐ
    enemy.nextTurnMs = now + random(600, 2500);
  }
  float speed = (ENEMY_BASE_SPEED + ENEMY_ACCEL * elapsedSec) * enemy.speedMul;
  enemy.pos = wrapAngle(enemy.pos + enemy.dir * speed * dt);
}

void checkCollision(uint32_t now) {
  if (now < invincibleUntilMs) return;

  // 同時に複数当たっても1フレームで消えるのは最も近い1つだけ
  int   hit     = -1;
  float nearest = HIT_DIST;
  for (int i = 0; i < NUM_DROPS; ++i) {
    if (!drops[i].alive) continue;
    float ad = fabsf(angleDiff(drops[i].pos, enemy.pos));
    if (ad < nearest) {
      nearest = ad;
      hit     = i;
    }
  }
  if (hit >= 0) {
    drops[hit].alive = false;
    --aliveCount;
    invincibleUntilMs = now + INVINCIBLE_MS;
    playSfx(SFX_HIT);
    vibrate(VIBE_HIT, VIBE_HIT_MS);
  }
}

// ===================== LED 描画 =====================

// posRad の位置に幅 sigma の光点を加算描画する。
// 分布は超ガウス関数。DROP_EDGE_SHARP が 1 なら普通のガウス分布で、
// 上げるほど中心が平らになり裾が急に落ちる。拡散板を通しても縁が残るのはこの形。
// （ガウス分布のままでは、指数を変えても幅が変わるだけで裾の形が相似のまま残る）
void addBlob(float posRad, float sigma, const CRGB& edge, const CRGB& center) {
  float centerLed = posRad / TWO_PI * NUM_LEDS * RING_DIR + RING_OFFSET_LED;
  int c0 = (int)floorf(centerLed);
  for (int k = -2; k <= 2; ++k) {
    int idx = ((c0 + k) % NUM_LEDS + NUM_LEDS) % NUM_LEDS;
    float dl = idx - centerLed;
    dl -= NUM_LEDS * roundf(dl / NUM_LEDS);
    float w = expf(-powf(dl * dl / (2.0f * sigma * sigma), DROP_EDGE_SHARP));
    if (w < 0.02f) continue;
    uint8_t wb = (uint8_t)(w * 255.0f);
    CRGB c = blend(edge, center, wb);
    c.nscale8_video(wb);
    leds[idx] += c;
  }
}

void drawDrops() {
  for (int i = 0; i < NUM_DROPS; ++i) {
    if (drops[i].alive) addBlob(drops[i].pos, DROP_SIGMA, DROP_EDGE, DROP_CENTER);
  }
}

void renderLeds(uint32_t now) {
  FastLED.clear();

  switch (state) {
    case GameState::CALIBRATION:
    case GameState::READY:
      // 水滴が傾きに反応して流れる。向き合わせは本体を回して物理的に行う
      drawDrops();
      break;

    case GameState::COUNTDOWN:
      drawDrops();
      // 敵は出現位置で点滅して予告
      if ((now / 250) % 2 == 0) {
        addBlob(enemy.pos, DROP_SIGMA, ENEMY_EDGE, ENEMY_CENTER);
      }
      break;

    case GameState::PLAYING: {
      bool blinkOff = (now < invincibleUntilMs) && ((now / 120) % 2 == 0);
      if (!blinkOff) drawDrops();
      addBlob(enemy.pos, DROP_SIGMA, ENEMY_EDGE, ENEMY_CENTER);
      break;
    }

    case GameState::GAME_OVER: {
      // 赤くゆっくり明滅
      uint8_t v = (uint8_t)((sinf(now * 0.004f) * 0.5f + 0.5f) * 90.0f);
      fill_solid(leds, NUM_LEDS, CRGB(v, 0, 0));
      break;
    }
  }

  FastLED.show();
}

// ===================== 画面描画 =====================

uint16_t colAccent(uint8_t scale = 255) {
  return canvas.color565(COL_ACCENT_R * scale / 255, COL_ACCENT_G * scale / 255,
                         COL_ACCENT_B * scale / 255);
}
uint16_t colDeep()   { return canvas.color565(COL_DEEP_R, COL_DEEP_G, COL_DEEP_B); }
uint16_t colText()   { return canvas.color565(COL_TEXT_R, COL_TEXT_G, COL_TEXT_B); }
uint16_t colSub()    { return canvas.color565(COL_SUB_R, COL_SUB_G, COL_SUB_B); }
uint16_t colDanger() { return canvas.color565(COL_DANGER_R, COL_DANGER_G, COL_DANGER_B); }

// 上から下へ暗くなる背景。8pxの帯で塗るので毎フレーム描いても軽い
void drawBackground() {
  for (int y = 0; y < SCR_H; y += 8) {
    float f = (float)y / SCR_H;
    canvas.fillRect(0, y, SCR_W, 8,
                    canvas.color565((uint8_t)(11 - 8 * f),
                                    (uint8_t)(18 - 13 * f),
                                    (uint8_t)(34 - 23 * f)));
  }
}

// 水滴の形（下の丸＋上向きの三角）。残機表示とタイトルの装飾で使う
void drawDropIcon(int x, int y, int r, uint16_t col) {
  canvas.fillCircle(x, y + r / 2, r, col);
  canvas.fillTriangle(x - r + 1, y + r / 2, x + r - 1, y + r / 2, x, y - r - r / 2, col);
}

// 残機。失った分も薄い枠で残し、あと何回やられると終わりかを見せる
void drawLives(int cx, int y, bool blinkOff) {
  const int pitch = 26;
  const int x0    = cx - (NUM_DROPS - 1) * pitch / 2;
  for (int i = 0; i < NUM_DROPS; ++i) {
    int x = x0 + i * pitch;
    if (i < aliveCount) {
      if (!blinkOff) drawDropIcon(x, y, 7, colAccent());
    } else {
      canvas.drawCircle(x, y + 3, 7, canvas.color565(40, 52, 70));
    }
  }
}

// 見出しの下に敷く細い区切り線。中央が明るく端で消える
void drawDivider(int cx, int y, int halfWidth) {
  for (int i = -halfWidth; i <= halfWidth; ++i) {
    uint8_t v = (uint8_t)(255 - 255 * abs(i) / halfWidth);
    canvas.drawPixel(cx + i, y, colAccent(v / 3));
  }
}

// ラベル付きのON/OFFトグル。ラベルの下にピル型スイッチを描く。
// 中心x=cx、縦中心y=TOG_Y_CENTER。ONは右にノブ＋アクセント色、OFFは左にノブ＋灰。
void drawToggle(int cx, const char* label, bool on) {
  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setTextColor(on ? colText() : colSub());
  canvas.drawString(label, cx, TOG_Y_CENTER - 16);

  const int tw = 46, th = 22;
  const int tx = cx - tw / 2;
  const int ty = TOG_Y_CENTER + 4 - th / 2;
  canvas.fillRoundRect(tx, ty, tw, th, th / 2,
                       on ? colDeep() : canvas.color565(38, 50, 68));
  int knobX = on ? (tx + tw - 11) : (tx + 11);
  canvas.fillCircle(knobX, ty + th / 2, 9,
                    on ? colAccent() : canvas.color565(120, 134, 156));
}

// バッテリー残量インジケータ。rightX を右端、y を縦中心にして本体＋残量バー＋%を描く。
// 充電中はアクセント色、20%以下は赤、それ以外は残量に応じて緑～橙。
void drawBattery(int rightX, int y) {
  int lvl = M5.Power.getBatteryLevel();
  if (lvl < 0) return;  // 取得不可（電池なし等）は何も出さない
  if (lvl > 100) lvl = 100;
  bool charging = (M5.Power.isCharging() == M5.Power.is_charging);

  const int bw = 26, bh = 13, nub = 3;
  const int bx = rightX - bw;
  const int by = y - bh / 2;
  canvas.drawRoundRect(bx, by, bw, bh, 3, colSub());
  canvas.fillRect(bx + bw, by + bh / 2 - 3, nub, 6, colSub());

  uint16_t fc = charging      ? colAccent()
              : (lvl <= 20)   ? colDanger()
              : (lvl <= 50)   ? canvas.color565(255, 198, 84)
                              : colAccent();
  int fillW = (bw - 4) * lvl / 100;
  if (fillW > 0) canvas.fillRoundRect(bx + 2, by + 2, fillW, bh - 4, 2, fc);

  char b[8];
  snprintf(b, sizeof(b), "%d%%", lvl);
  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextDatum(textdatum_t::middle_right);
  canvas.setTextColor(colSub());
  canvas.drawString(b, bx - 6, y);
  canvas.setTextDatum(textdatum_t::middle_center);  // 呼び出し側の既定へ戻す
}

void renderScreen(uint32_t now) {
  // 転送が重いので、動きのある画面だけ細かく更新する
  const uint32_t interval = (state == GameState::CALIBRATION) ? 50 : 100;
  static uint32_t lastDraw = 0;
  if (now - lastDraw < interval) return;
  lastDraw = now;

  drawBackground();
  canvas.setTextDatum(textdatum_t::middle_center);

  const int cx = SCR_W / 2;
  const int cy = SCR_H / 2;
  char buf[32];

  switch (state) {
    case GameState::CALIBRATION: {
      canvas.setFont(&fonts::FreeSansBold9pt7b);
      canvas.setTextColor(colSub());
      canvas.drawString("CALIBRATION", cx, 18);
      if ((now / 600) % 2 == 0) {
        canvas.setTextColor(colAccent(200));
        canvas.drawString("TOUCH RING TO START", cx, 40);
      }

      // リングのミラー表示。明るさを計算し直さず、この直前に renderLeds() が作った
      // LEDバッファをそのまま描く。水滴が重なって加算された分もそのまま出る
      const int ringCy = 116;
      const int r      = 58;
      for (int i = 0; i < NUM_LEDS; ++i) {
        // LED番号iを置く角度は addBlob の写像の逆。RING_OFFSET_LED を打ち消して
        // 傾きに対する本来の向きで描かないと、位置合わせの基準にならない
        float a = (i - RING_OFFSET_LED) * RING_DIR * TWO_PI / NUM_LEDS;
        int   x = cx + (int)(cosf(a) * r);
        int   y = ringCy + (int)(sinf(a) * r);

        const CRGB& c = leds[i];
        uint8_t v = c.r > c.g ? c.r : c.g;
        if (c.b > v) v = c.b;

        if (v < 8) {
          canvas.fillCircle(x, y, 1, canvas.color565(30, 46, 70));
        } else {
          // 画面は白より明るくできないので、重なりの強さは点の大きさでも表す
          canvas.fillCircle(x, y, 2 + v * 2 / 255, canvas.color565(c.r, c.g, c.b));
        }
      }

      // 傾きインジケータ：低い側へ転がる水準器
      canvas.drawCircle(cx, ringCy, 15, canvas.color565(38, 50, 68));
      int bx = cx + (int)(tiltX * (r - 20));
      int by = ringCy + (int)(tiltY * (r - 20));
      canvas.fillCircle(bx, by, 6, colText());

      // 輝度スライダー。ここをドラッグしても次の画面には進まない
      const int knobX = SLIDER_X0
                      + (brightness - BRIGHTNESS_MIN) * (SLIDER_X1 - SLIDER_X0)
                        / (BRIGHTNESS_MAX - BRIGHTNESS_MIN);
      canvas.setTextDatum(textdatum_t::middle_left);
      canvas.setTextColor(colSub());
      canvas.drawString("BRIGHTNESS", SLIDER_X0, SLIDER_Y - 24);
      canvas.setTextDatum(textdatum_t::middle_right);
      canvas.setTextColor(colText());
      snprintf(buf, sizeof(buf), "%d", brightness);
      canvas.drawString(buf, SLIDER_X1, SLIDER_Y - 24);
      canvas.setTextDatum(textdatum_t::middle_center);

      canvas.fillRoundRect(SLIDER_X0, SLIDER_Y - 3, SLIDER_X1 - SLIDER_X0, 6, 3,
                           canvas.color565(34, 44, 60));
      canvas.fillRoundRect(SLIDER_X0, SLIDER_Y - 3, knobX - SLIDER_X0, 6, 3, colDeep());
      canvas.fillCircle(knobX, SLIDER_Y, 10, colAccent());
      canvas.fillCircle(knobX, SLIDER_Y, 5, canvas.color565(14, 24, 44));

      // 音・振動のトグル（リング左右の余白）
      drawToggle(TOG_SOUND_CX, "SOUND", soundOn);
      drawToggle(TOG_VIBE_CX,  "VIBE",  vibeOn);
      break;
    }

    case GameState::READY: {
      drawBattery(SCR_W - 14, 18);  // 右上にバッテリー残量

      canvas.setFont(&fonts::FreeSansBold18pt7b);
      canvas.setTextColor(colAccent());
      canvas.drawString("WATER DROP", cx, 62);
      canvas.setFont(&fonts::FreeSansBold24pt7b);
      canvas.setTextColor(colText());
      canvas.drawString("SURVIVAL", cx, 104);

      drawDivider(cx, 130, 120);

      // 開始時の残機を水滴で見せる
      for (int i = 0; i < NUM_DROPS; ++i) {
        drawDropIcon(cx - (NUM_DROPS - 1) * 13 + i * 26, 158, 7, colAccent(190));
      }

      canvas.setFont(&fonts::FreeSansBold9pt7b);
      canvas.setTextColor(colSub());
      if (bestSec > 0.0f) {
        snprintf(buf, sizeof(buf), "BEST   %.1f s", bestSec);
      } else {
        snprintf(buf, sizeof(buf), "NO RECORD YET");
      }
      canvas.drawString(buf, cx, 192);

      if ((now / 600) % 2 == 0) {
        canvas.setTextColor(colText());
        canvas.drawString("TOUCH TO START", cx, 220);
      }
      break;
    }

    case GameState::COUNTDOWN: {
      int   count    = countdownNumber(now);
      float remain   = (countdownEndMs > now ? countdownEndMs - now : 0) / (float)COUNTDOWN_MS;

      canvas.setFont(&fonts::FreeSansBold9pt7b);
      canvas.setTextColor(colSub());
      canvas.drawString("GET READY", cx, 34);

      // 残り時間が減るほど短くなる円弧
      canvas.drawArc(cx, cy + 8, 76, 78, -90.0f, 270.0f, canvas.color565(30, 40, 56));
      if (remain > 0.0f) {
        canvas.fillArc(cx, cy + 8, 74, 80, -90.0f, -90.0f + 360.0f * remain, colAccent());
      }

      canvas.setFont(&fonts::Font7);
      canvas.setTextColor(colText());
      snprintf(buf, sizeof(buf), "%d", count);
      canvas.drawString(buf, cx, cy + 8);
      break;
    }

    case GameState::PLAYING: {
      // プレイ中は経過時間と残機のみ。水滴と敵の位置は絶対に出さない
      float elapsed = (now - gameStartMs) / 1000.0f;

      canvas.setFont(&fonts::FreeSansBold9pt7b);
      canvas.setTextColor(colSub());
      canvas.drawString("SURVIVED", cx, 34);

      canvas.setFont(&fonts::Font7);
      canvas.setTextColor(colText());
      snprintf(buf, sizeof(buf), "%.1f", elapsed);
      canvas.drawString(buf, cx, 96);

      // 被弾直後の無敵中は残機を点滅させる
      bool blinkOff = (now < invincibleUntilMs) && ((now / 150) % 2 == 0);
      drawLives(cx, 156, blinkOff);

      // 敵の加速具合。位置ではなく「どれだけ危険になったか」だけを示す
      float ramp = ENEMY_ACCEL * elapsed / ENEMY_BASE_SPEED;
      if (ramp > 1.0f) ramp = 1.0f;
      const int barX = 60, barW = SCR_W - 120, barY = 206;
      canvas.setFont(&fonts::FreeSansBold9pt7b);
      canvas.setTextDatum(textdatum_t::middle_left);
      canvas.setTextColor(colSub());
      canvas.drawString("SPEED", barX, barY - 16);
      canvas.setTextDatum(textdatum_t::middle_center);
      canvas.fillRoundRect(barX, barY, barW, 5, 2, canvas.color565(34, 44, 60));
      canvas.fillRoundRect(barX, barY, (int)(barW * ramp), 5, 2,
                           canvas.color565((uint8_t)(90 + 165 * ramp),
                                           (uint8_t)(210 - 128 * ramp),
                                           (uint8_t)(255 - 193 * ramp)));
      break;
    }

    case GameState::GAME_OVER: {
      canvas.setFont(&fonts::FreeSansBold18pt7b);
      canvas.setTextColor(colDanger());
      canvas.drawString("GAME OVER", cx, 44);

      drawDivider(cx, 68, 120);

      canvas.setFont(&fonts::Font7);
      canvas.setTextColor(colText());
      snprintf(buf, sizeof(buf), "%.1f", survivedSec);
      canvas.drawString(buf, cx, 116);

      canvas.setFont(&fonts::FreeSansBold9pt7b);
      if (lastWasBest) {
        // 更新したときだけ枠付きで強調する
        canvas.drawRoundRect(cx - 66, 156, 132, 26, 13, colAccent());
        canvas.setTextColor(colAccent());
        canvas.drawString("NEW RECORD", cx, 169);
      } else {
        canvas.setTextColor(colSub());
        snprintf(buf, sizeof(buf), "BEST   %.1f s", bestSec);
        canvas.drawString(buf, cx, 169);
      }

      if (now - gameOverMs > 600 && (now / 600) % 2 == 0) {
        canvas.setTextColor(colText());
        canvas.drawString("TOUCH TO TITLE", cx, 214);
      }
      break;
    }
  }

  canvas.pushSprite(scrX, scrY);
}

// ===================== タッチ入力 =====================

// CoreS3は物理ボタンが無いのでタッチのみ。Core2は画面下のボタンでも進めるようにする。
bool wasTapped() {
  if (M5.Touch.getDetail().wasPressed()) return true;
#if defined(BOARD_CORE2)
  if (M5.BtnA.wasPressed() || M5.BtnB.wasPressed() || M5.BtnC.wasPressed()) return true;
#endif
  return false;
}

void setBrightnessFromSlider(int localX) {
  int range = BRIGHTNESS_MAX - BRIGHTNESS_MIN;
  int v = BRIGHTNESS_MIN + (localX - SLIDER_X0) * range / (SLIDER_X1 - SLIDER_X0);
  if (v < BRIGHTNESS_MIN) v = BRIGHTNESS_MIN;
  if (v > BRIGHTNESS_MAX) v = BRIGHTNESS_MAX;
  brightness = (uint8_t)v;
  FastLED.setBrightness(brightness);
}

// キャリブレーション画面下部のスライダーを操作したら true。
// 操作中は画面を進めないよう、呼び出し側で以降の処理を打ち切る
bool handleBrightnessSlider() {
  static bool dragging = false;

  auto t = M5.Touch.getDetail();
  int localX = t.x - scrX;
  int localY = t.y - scrY;

  // Core2は画面外の下側にA/B/Cボタン領域があるので、スプライト内に収まる範囲だけを拾う
  bool inSlider = (localY >= SLIDER_HIT_TOP) && (localY < SCR_H);

  if (t.wasPressed() && inSlider) dragging = true;
  if (!dragging) return false;

  if (t.isPressed()) {
    setBrightnessFromSlider(localX);
    return true;
  }
  dragging = false;
  return true;  // 指を離したフレームも画面遷移には使わない
}

// キャリブレーション画面の音/振動トグルを叩いたら状態を反転して true。
// トグルを操作したフレームは画面遷移に使わない。
bool handleToggleTap() {
  auto t = M5.Touch.getDetail();
  if (!t.wasPressed()) return false;

  int lx = t.x - scrX, ly = t.y - scrY;
  if (ly < TOG_Y_TOP || ly > TOG_Y_BOT) return false;

  if (abs(lx - TOG_SOUND_CX) <= TOG_HALF) {
    soundOn = !soundOn;
    playSfx(SFX_TAP);                          // 入れた瞬間だけ確認音（切った時はガードで無音）
    vibrate(VIBE_TRANSITION, VIBE_TRANS_MS);
    return true;
  }
  if (abs(lx - TOG_VIBE_CX) <= TOG_HALF) {
    vibeOn = !vibeOn;
    playSfx(SFX_TAP);
    vibrate(VIBE_TRANSITION, VIBE_TRANS_MS);   // 入れた瞬間だけ確認振動（切った時はガードで無反応）
    return true;
  }
  return false;
}

void handleTouch(uint32_t now) {
  if (state == GameState::CALIBRATION) {
    if (handleBrightnessSlider()) return;
    if (handleToggleTap()) return;
  }

  if (!wasTapped()) return;

  switch (state) {
    case GameState::CALIBRATION:
      playSfx(SFX_TAP);
      enterReady();
      break;
    case GameState::READY:
      playSfx(SFX_TAP);
      startCountdown();
      break;
    case GameState::GAME_OVER:
      if (now - gameOverMs > 600) {  // 誤タッチ防止に少し待つ
        playSfx(SFX_TAP);
        enterReady();
      }
      break;
    default:
      break;
  }
}

void loop() {
  static uint32_t lastMs = millis();
  uint32_t now = millis();
  float dt = (now - lastMs) / 1000.0f;
  lastMs = now;
  if (dt > 0.03f) dt = 0.03f;

  M5.update();
  updateTilt();
  handleTouch(now);

  // 非ブロッキングの振動停止
  if (vibeUntilMs != 0 && now >= vibeUntilMs) {
    M5.Power.setVibration(0);
    vibeUntilMs = 0;
  }

  switch (state) {
    case GameState::CALIBRATION:
    case GameState::READY:
      updateDrops(dt);
      break;

    case GameState::COUNTDOWN: {
      updateDrops(dt);  // 敵は出現位置で静止したまま

      int count = countdownNumber(now);
      if (count != lastCountTick && count >= 1 && count <= 3) {
        lastCountTick = count;
        // 3→2→1 と数字が減るほど音程を上げる
        static const float pitch[3] = {1.26f, 1.12f, 1.00f};
        playSfx(SFX_TICK, pitch[count - 1]);
      }

      if (now >= countdownEndMs) startGame();
      break;
    }

    case GameState::PLAYING: {
      float elapsed = (now - gameStartMs) / 1000.0f;
      updateDrops(dt);
      updateEnemy(dt, elapsed);
      checkCollision(now);

      if (aliveCount == 0) {
        state       = GameState::GAME_OVER;
        gameOverMs  = now;
        survivedSec = elapsed;

        // bestSec が 0 の初回は「更新」扱いしない。そうしないと起動後の1回目が
        // 必ずベスト更新になり、ゲームオーバー音が毎回ファンファーレに化ける
        bool newBest = (bestSec > 0.0f) && (survivedSec > bestSec);
        if (survivedSec > bestSec) bestSec = survivedSec;
        lastWasBest = newBest;

        // まず負けた音を鳴らし切ってから、更新時だけ祝う
        playSfx(SFX_OVER);
        bestFanfareMs = newBest ? now + 1800 : 0;

        // ゲームオーバーは専用の強い振動。汎用の遷移振動が二重に鳴らないよう prevState も進める
        vibrate(VIBE_OVER, VIBE_OVER_MS);
        prevState = state;
      }
      break;
    }

    case GameState::GAME_OVER:
      if (bestFanfareMs != 0 && now >= bestFanfareMs) {
        bestFanfareMs = 0;
        playSfx(SFX_BEST);
      }
      break;
  }

  // 画面が切り替わったら軽く振動（ゲームオーバーは上で処理済みなので prevState が進んでいる）
  if (state != prevState) {
    vibrate(VIBE_TRANSITION, VIBE_TRANS_MS);
    prevState = state;
  }

  renderLeds(now);
  renderScreen(now);

  delay(10);
}
