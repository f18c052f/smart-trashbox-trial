// m_drive: 03 の駆動ベースを床で走らせるファーム。
//   走行モード: DualSense で3輪オムニを手で走らせる（前後左右・斜め、その場で回る）。
//   計測モード: 止まった所から、決まった強さを 0.4 / 0.6 / 0.9 秒出して止め、動いた距離（エンコーダ）と電池の電圧を記録する。
// 01 の k_teleop（段階3で合格）を土台にし、止める仕組みはそのまま引き継いだ。足したもの: 3輪オムニの計算、オドメトリ、
// 電池の低電圧保護と PWM の上限、計測モード、Flash（LittleFS）への記録。
// 2026-12-17 足したもの: 走行モードの速さの制御（3 輪それぞれをエンコーダで測った速さに合わせる PI）。計測モードは前と同じ（決まった強さ）。
// 計画と使い方: trials/03-mobile-base/firmware/README.md、床の手順: floor-procedure.md
// ボード: esp32_bluepad32 の ESP32 Dev Module（01 と同じ。Flash Size 4MB、Partition Scheme は Default のまま）
// シリアルモニタ: 115200 bps、行末は「改行」
//
// 操作（DualSense）:
//   オプション      走行モード ⇔ 計測モード（全部止め、スティックを中央に戻すまで出さない）
//   L1              デッドマン。押しているあいだだけ動く
//   十字キーの上下  走行の上限（250 → 450 → 650 → 900 mm/s）/ 計測の強さ（30 → 50 → 70 → 100%）を切り替える（プレイヤー LED の数 1〜4）
//   走行モード:
//     左スティック  動く向きと速さ（上 = 前 = 奥、+Y）。真上・真下・真横から 10° 以内は、真上・真下・真横にそろえる
//                   右スティックの左右: その場で回る（左 = 左回り）
//     L1 を離すと、速さを 0 へ下げながらブレーキで止める（止まったら惰性。手で押せる）
//     □  オドメトリを 0 にする   △  いまの位置を記録する（どちらも出力が 0 のときだけ）
//   計測モード:
//     L1 を押し、左スティックを前・後・右・左のどれかへ 7 割以上倒したまま、□ 0.4 秒 / △ 0.6 秒 / ○ 0.9 秒
//     → その向きに強さをいきなり出し、時間がたったらブレーキ 0.5 秒 → 惰性。途中で L1 を離すと、すぐブレーキ
//
// 止める仕組み（k_teleop と同じ。L1 のほかは、どれも全部の輪の出力をすぐ 0 にする）:
//   L1 を離す、指令ウォッチドッグ、DualSense が切れる、ロック保護、向きの見張り、シリアルの s。足したもの: 電池切れ（低電圧保護）。
//   L1 を離したとき以外は、スティックを中央に戻すまで出さない。書き込み・リセットの直後、つないだ直後、12V が来た直後、
//   モードを切り替えたとき、計測で 1 回走ったあとも同じ。
//
// ライトバー: 緑 走行で出せる / 青 計測で出せる / 赤 スティックを中央に戻すのを待つ / 白 12V が無い / 紫 電池が少ない・電池切れ
// 振動: 強く長く 3 回（約 1 秒）= 止める仕組みが働いた、2 回 = 電池の注意、1 回 = 切り替え・受け付けた・計測の終わり、短く弱く = 受け付けない
//
// シリアルから送る文字:
//   s 止める / w DualSense の値を 1 秒読まない（ウォッチドッグの試験） / r count とオドメトリを 0 に
//   d 記録（計測の結果・位置・出来事） / a 記録を全部（10ms ごとの行も） / e 記録を消す（2 回） / h 説明
//
// モータにつながる GPIO（19・23・21・25・22・26）を動かす。GPIO27（LED のテープ）には触らない（R17 で L のまま）。

#include <Bluepad32.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <driver/pcnt.h>
#include <math.h>

// ======== 測って直す値 ========

// エンコーダの A相（輪ごと。k_teleop と同じ表）。正転（軸側から見て時計回り）で count が増えたら true（黄が A相）
const bool YELLOW_IS_A[3] = {true, true, true};

// 輪の向き（中心から見た角度。X が右、Y が前 = 奥、左回りが +）。plan.md の配置。組んでから測って直す
const float WHEEL_DEG[3] = {330.0f, 90.0f, 210.0f};  // 輪0 右手前、輪1 奥、輪2 左手前
const float ROBOT_R_MM = 115.0f;                     // 中心 → ホイールの中心面
const float WHEEL_D_MM = 56.0f;                      // ホイールの径（採寸 L）。床で巻尺と比べて実効径に直す
const float COUNTS_PER_REV = 836.0f;                 // 出力軸 1 回転のカウント（4 逓倍。11 × 19 × 4 の目安）。数えていない
// 距離の倍率: 床でまっすぐ約 2m 走り、巻尺 ÷ オドメトリ を 3 回測った平均（1.067・1.075・1.079。2026-12-17）。
// 径 56.0mm（外径）とカウント 836 のままだと、オドメトリが 7% 短く出る。径は外径より大きくなれないので、カウントの見込みか
// 径の採寸のどちらが違うかは分からない。オドメトリと走行の速さに効くのは「径 ÷ カウント」だけなので、ここでまとめて直す
const float ODO_SCALE = 1.074f;

// ---- 電池（README の「電池の低電圧保護」） ----
// 段階2の H-1 の式（この ESP32 と R1・R2 の組み合わせのもの）: 電池の電圧 [V] = VBAT_K × pinmV ÷ 1000 + VBAT_B
const float VBAT_K = 5.472f;
const float VBAT_B = -0.090f;
const float VBAT_ON_V = 8.0f;          // これ以上なら 12V が来ている
const float START_V = 11.1f;           // 12V が来たとき、これ未満なら始めない（1 セル 3.7V）
const float WARN_V = 10.5f;            // 出しているあいだ、これ未満が LV_HOLD_MS 続いたら注意（1 セル 3.5V）
const float CUT_V = 10.0f;             // 出しているあいだ、これ未満が LV_HOLD_MS 続いたら電池切れ（1 セル 3.33V）
const uint32_t LV_HOLD_MS = 2000;      // 注意・電池切れの時間判定
const uint32_t LV_AFTER_MS = 3000;     // 止めてからこの時間までは判定を続ける
const uint32_t V_ON_MS = 1000;         // 12V が来てから・11.1V 以上になってから、これだけ続いたら判定する
const float V_TAU_MS = 500.0f;         // 移動平均の時定数
const uint32_t V_SAMPLE_MS = 10;       // 電圧を読む間隔
const float PWM_REF_V = 12.0f;         // PWM の上限: 電圧がこれより高いと、デューティに PWM_REF_V ÷ 電圧 を掛ける
const uint32_t WARN_REPEAT_MS = 30000; // 注意の振動をくり返す間隔

// ---- 操作 ----
const int STICK_DEADZONE = 40;                            // 中央から ±40（約 8%）は 0。スティックは -512〜511
const int PRESETS[4] = {300, 500, 700, 1000};             // 計測の強さ（‰）
const float DRIVE_MMPS[4] = {250.0f, 450.0f, 650.0f, 900.0f};  // 走行の上限（ホイールの周速 mm/s。いちばん速い輪がこの速さ）
// プレイヤー LED に渡す値。Bluepad32 は DualSense では値を「何番目の人か」とみなし、5 で割った余りで
// {なし, 1 個, 2 個, 3 個, 4 個} の点け方を選ぶ（libbluepad32.a の led_values = 00 04 0a 15 1b を見て確かめた。2026-12-17）。
// 前は 1〜4 個のつもりで 0x01・0x03・0x07・0x0f を渡していて、1・3・2・0 個になっていた
const uint8_t PRESET_LEDS[4] = {1, 2, 3, 4};
const float ROT_SCALE = 0.5f;                             // 右スティックをいっぱいに倒すと、3 輪とも上限の半分
const float DIR_MIN = 0.7f;                               // 計測: スティックをこれ以上倒した向きに走る
const float SNAP_DEG = 10.0f;                             // 走行: 左スティックが真上・真下・真横からこれ以内なら、そろえる

// ---- 止める仕組み（k_teleop と同じ） ----
const uint32_t WATCHDOG_MS = 250;   // DualSense の値がこれより長く届かなければ止める
const uint32_t MUTE_MS = 1000;      // w を送ったとき、値を読まない時間
const uint32_t STOP_WAIT_MS = 500;  // 向きを変える前に、出力 0 のまま待つ時間
const int32_t STOP_CPS = 20;        // エンコーダがこれより遅ければ止まっている
const int LOCK_DUTY = 200;          // ロック保護: これ（‰）以上を出していて
const int32_t LOCK_CPS = 20;        //   エンコーダがこれより遅い状態が
const uint32_t LOCK_MS = 1000;      //   これだけ続いたら止める
const int32_t REVERSE_CPS = 100;    // 向きの見張り: 出している向きと逆にこれより速く回る状態が
const uint32_t REVERSE_MS = 300;    //   これだけ続いたら止める
// 信号の見張り（2026-12-17 足した。README の「信号の見張り」）: 0.1 秒で、黄・緑の変わり目をこれ以上数えたのに
// count の動いた幅（窓の中のいちばん大きい値 − いちばん小さい値）が SPLIT_SPAN 以下なら、1 本切れたと見る
// （黄か緑の 1 本が切れると、count は 1 つの値と ±1 を行き来する）。
// 前は「count の伸びが変わり目の 1/4 未満」で見ていたが、輪が窓の中で向きを変えると伸びが 0 近くになり、
// 床で 3 輪とも切れたと誤って見た（起動 32、2026-12-17）。向きを変えるときは、行って戻るので幅が大きい。
// 止めずに、その輪は見込み（KFF × 指令 ＋ 切れる前の積分）だけで回し続ける。変わり目と count がまた合えば（半分以上）、ふつうの制御に戻す
const int32_t SPLIT_EDGES = 12;  // 0.1 秒で 12（120 count/s）
const int32_t SPLIT_SPAN = 2;    // 1 本切れたときの幅は 1。ひげの分を 1 足す
const int SPLIT_LOG_MAX = 20;    // 記録に残す切れた・戻ったの数（起動ごと。線がばたついて記録がいっぱいにならないように）
// 届かなかった時間の記録（起動 32 で、横・斜めに走るとウォッチドッグがよく働いた。モータの強さとの関係を見る。2026-12-17）
const uint32_t GAP_LOG_MS = 100;  // DualSense の値がこれより長く届かなかったら、届いたときに記録に残す（止めるのは WATCHDOG_MS）
const int GAP_LOG_MAX = 40;       // 記録に残す数（起動ごと）

// ---- 走行モードの速さの制御（2026-12-17 足した。README の「走行モードの速さの制御」） ----
// 輪ごとに: 出す強さ = 見込み（KFF × 指令の速さ）＋ KP × 速さの差 ＋ 積分（KI）。値は床で直す
const uint32_t CTL_MS = 10;          // 制御の間隔
const int SPD_N = 2;                 // 速さは、CTL_MS × 2（約 20ms）の count の変化から出す
const float ACCEL_MMPS2 = 900.0f;    // 指令の速さを上げる割合（0 → 900mm/s に 1 秒）
const float DECEL_MMPS2 = 1800.0f;   // スティックを戻したとき・向きを変えるときに下げる割合（900mm/s から 0.5 秒）
const float STOP_MMPS2 = 3000.0f;    // L1 を離したときに下げる割合（900mm/s から 0.3 秒）
const uint32_t STOP_HOLD_MS = 1500;  // L1 を離してから、止めにいく（ブレーキを使う）時間の上限。そのあとは惰性
const float KFF = 0.16f;             // 見込み: 指令 1 count/s あたりの強さ（‰）。100% で約 6000 count/s の目安
const float KP = 0.15f;              // 速さの差 1 count/s あたりの強さ（‰）
const float KI = 1.5f;               // 速さの差 1 count/s が 1 秒続いたときに足す強さ（‰）
const float BREAK_RATE = 1000.0f;    // 回りだしていない輪は、積分を 1 秒で 1000‰ の割合で上げる（回りだす前にロック保護が働かないように）
const float MIN_CPS = 100.0f;        // 指令がこれ（count/s。約 21mm/s）より遅い輪は 0 とみなす（荷重で回りだせない遅さ）

// ---- 計測 ----
const uint32_t RUN_T_MS[3] = {400, 600, 900};  // □ △ ○
const uint32_t BRAKE_MS = 500;                 // 出し終えてからブレーキをかける時間
const uint32_t TAIL_MS = 1000;                 // ブレーキを始めてから記録を終えるまで（ブレーキ 0.5 秒 ＋ 惰性 0.5 秒）
const uint32_t SAMPLE_MS = 10;                 // 記録の間隔
const int MAX_SAMPLES = 220;                   // 0.9 秒 ＋ 1.0 秒 ÷ 10ms = 190 に余裕

// ---- ピン ----
const int VBAT_PIN = 32;  // VBAT_SENSE（ADC1）
const int LED_PIN = 2;    // ESP32 の青い LED。計測で出しているあいだだけ点ける（動画の目印）

// ---- PWM（k_teleop と同じ） ----
const uint32_t PWM_FREQ = 20000;               // 20kHz（耳に聞こえない）
const uint8_t PWM_BITS = 10;
const uint32_t PWM_MAX = (1 << PWM_BITS) - 1;  // 1023。ledcWrite はこの値のとき H のままにする

// ---- エンコーダ（k_teleop と同じ。4逓倍、A が B より先に変わる向きで増える） ----
const int16_t LIMIT = 30000;

// ---- 記録 ----
const char* LOG_PATH = "/log.csv";
const size_t FS_MARGIN = 32768;  // Flash の空きがこれを切ったら書かない

// ======== 輪 ========

struct Wheel {
  int in1Pin;     // ドライバの IN1（正転）
  int in2Pin;     // ドライバの IN2（逆転）
  int chIn1;      // PWM のチャネル
  int chIn2;
  int yellowPin;  // エンコーダの黄（R10・R12・R14 経由）
  int greenPin;   // エンコーダの緑（R11・R13・R15 経由）
  pcnt_unit_t unit;
  // エンコーダ
  int16_t lastRaw;
  int32_t total;
  int32_t lastTotal;
  int32_t cps;
  int32_t odoLast;  // オドメトリで最後に使った total
  // 出力
  int dir;               // +1 正転、−1 逆転
  int out;               // 出している強さ（0〜1000、‰）
  bool braking;          // ブレーキ（IN1・IN2 とも H）をかけているか
  uint32_t lastNonZero;  // 出力（かブレーキ）が最後に 0 でなかった時刻
  uint32_t lockSince;    // ロックの条件が始まった時刻（0 は条件が無い）
  uint32_t reverseSince;
  // 信号の見張り（下の表には書かない。0 で始まる）
  int16_t edgeLastRaw;  // 変わり目を数える PCNT（EDGE_UNIT）の前の値
  int32_t winCount;     // 0.1 秒の窓での count の変化
  int32_t winEdges;     // 0.1 秒の窓での、黄・緑の変わり目の数（向きに関係なく）
  bool split;           // 1 本切れていると見ている（速さの制御は見込みだけで回す）
  bool edgeChecked;     // 起動してから最初に回ったとき、変わり目を数えているかを 1 回確かめた
  int32_t winMin;       // 0.1 秒の窓の中での total のいちばん小さい値・大きい値（loop ごとに見る）
  int32_t winMax;
};
// 信号の見張りに使う PCNT（輪0〜2。0〜2 は count に使っている）
const pcnt_unit_t EDGE_UNIT[3] = {PCNT_UNIT_3, PCNT_UNIT_4, PCNT_UNIT_5};
int splitLogged = 0;  // 起動してから記録に残した、切れた・戻ったの数
int gapLogged = 0;    // 起動してから記録に残した、届かなかった時間の数
int dutyAtData[3] = {0, 0, 0};  // 最後に値が届いたときの 3 輪の強さ（%、向きつき。ブレーキは 0）
uint32_t loopMaxSinceData = 0;  // 最後に値が届いてからの、loop の間隔のいちばん長いもの（ms。ESP32 が止まっていなかったかを見る）
bool mutedSinceData = false;    // w で値を読まなかった時間がはさまった（そのときは記録しない）
bool simCut = false;  // シリアルの x: 輪2 の B 相が切れたまねをしている（12V が無いときだけ）

Wheel wheels[3] = {
    {19, 23, 0, 1, 4, 13, PCNT_UNIT_0, 0, 0, 0, 0, 0, +1, 0, false, 0, 0, 0},   // 輪0: U1・M0
    {21, 25, 2, 3, 14, 16, PCNT_UNIT_1, 0, 0, 0, 0, 0, +1, 0, false, 0, 0, 0},  // 輪1: U2・M1
    {22, 26, 4, 5, 17, 18, PCNT_UNIT_2, 0, 0, 0, 0, 0, +1, 0, false, 0, 0, 0},  // 輪2: U3・M2
};

// 走行モードの速さの制御（輪ごと）
struct SpeedCtl {
  float tgt;    // いまの指令の速さ（count/s。+ が正転。上げ下げの割合で、スティックの指令へ近づけたもの）
  float integ;  // 積分（‰）
  float meas;   // 測った速さ（count/s）
  int lastS;    // 前の回の指令の向き（+1・−1・0）。変わったら積分を 0 に
  float hold;      // 信号の見張り: 切れる前の積分の大きさ（‰）。見込みだけで回すときに足す（荷重のぶん）
  float integWin;  // 0.1 秒の窓の始めの積分（切れた窓では count が伸びないぶん積分が膨らむので、その前の値を使う）
  int32_t hist[SPD_N + 1];  // CTL_MS ごとの total（速さを出す窓）
  uint32_t histT[SPD_N + 1];
};
SpeedCtl spd[3];
int histI = 0;
uint32_t lastCtl = 0;
uint32_t stopHoldUntil = 0;  // L1 を離したあと、この時刻まで止めにいく

float SN[3], CS[3];  // 輪の向きの sin・cos
float MINV[3][3];    // 3 輪の周速 → 機体の動き（右、前、R × 回った角度）
float mmPerCount = 0;

// ======== DualSense ========

ControllerPtr pad = nullptr;
bool haveData = false;   // つないでから値が一度でも届いたか
uint32_t lastData = 0;   // 最後に値が届いた時刻
uint32_t muteUntil = 0;  // w を送ったとき、この時刻まで値を読まない
bool muting = false;
float sx = 0, sy = 0, rot = 0;  // 左スティック（右・前、−1〜1）、右スティック（左回りが +）
bool l1 = false;
uint16_t lastBtn = 0xffff, lastMisc = 0xffff;
uint8_t lastDpad = 0xff;
uint32_t gapThisWindow = 0;
uint32_t maxGap = 0;
uint32_t lastColor = 0xffffffff;
int rumbleLeft = 0;
uint32_t rumbleNext = 0;
bool rumbleIsStrong = false;  // いま続けている振動が「止める仕組みが働いた」の合図か

// ======== 状態 ========

enum Mode { MODE_DRIVE = 0, MODE_MEASURE = 1 };
Mode mode = MODE_DRIVE;
int presetIdx[2] = {0, 0};  // [走行の上限, 計測の強さ]
bool ready = false;         // スティックを中央に戻したか（出してよいか）
int pendingStart = -1;      // 計測: 押されたボタン（0 □、1 △、2 ○）

// 電池
enum Pwr { PWR_NO12V, PWR_LOW, PWR_OK };
Pwr pwr = PWR_NO12V;
float vInst = 0, vFilt = 0;  // 1 回の読み（4 回の平均）と、移動平均 [V]
bool vInit = false;
uint32_t lastVSample = 0;
bool warned = false, cut = false;
uint32_t onSince = 0, startOkSince = 0, warnSince = 0, cutSince = 0, lastWarnRumble = 0, lastOutputMs = 0;
float pwmScale = 1.0f;

// オドメトリ
struct Pose {
  float x, y, th, path;  // 右 mm、前 mm、回った角度 rad（左回りが +）、道のりの長さ mm
};
Pose odo = {0, 0, 0, 0};
float vMinDrive = 99.0f;  // □ で 0 にしてから、出しているあいだにいちばん下がった電圧
int32_t odoBase[3] = {0, 0, 0};  // □ で 0 にしたときの 3 輪の total（△ の記録に、そこからの count を残す）

// 計測
enum RunPhase { RUN_IDLE = 0, RUN_OUT = 1, RUN_BRAKE = 2, RUN_TAIL = 3 };
RunPhase runPhase = RUN_IDLE;
const char* DIR_NAME[4] = {"前", "後", "右", "左"};
const char DIR_CODE[4] = {'F', 'B', 'R', 'L'};
const float DIR_X[4] = {0, 0, 1, -1};
const float DIR_Y[4] = {1, -1, 0, 0};
uint32_t runNo = 0;
int runDir = 0;
uint32_t runT = 0;
int runLevel = 0;
uint32_t runStart = 0, brakeStart = 0, tailEnd = 0, runTActual = 0, lastSampleMs = 0;
int32_t runBase[3];
int32_t cT[3];
Pose runPose, poseT;
bool tCaptured = false;
const char* runResult = nullptr;
float vRest = 0, vMinRun = 0;

struct Sample {
  uint16_t t;   // 始めてから ms
  uint8_t ph;   // 1 出している、2 ブレーキ、3 惰性
  uint16_t cv;  // 電圧 × 100
  int32_t c[3];
};
Sample samples[MAX_SAMPLES];
int nSamples = 0;

// 記録
bool fsOk = false, logFull = false, bootHeaderDone = false;
uint32_t bootNo = 0;
uint32_t markNo = 0;
uint32_t eraseArmedUntil = 0;
const int EVQ_MAX = 16;  // 走っているあいだは Flash に書かないので、届かなかった時間の行がたまる
char evq[EVQ_MAX][96];
int evqN = 0;

// ======== 出力 ========

// 向きと強さ（0〜1000）を、その輪の IN1・IN2 に出す。使わない側を先に L にする。PWM の上限を掛ける
void applyOutput(const Wheel& w, int d, int permille) {
  uint32_t duty = (uint32_t)lroundf(permille * pwmScale * PWM_MAX / 1000.0f);  // 1000 → 1023（H のまま）
  if (duty > PWM_MAX) duty = PWM_MAX;
  if (d > 0) {
    ledcWrite(w.chIn2, 0);
    ledcWrite(w.chIn1, duty);
  } else {
    ledcWrite(w.chIn1, 0);
    ledcWrite(w.chIn2, duty);
  }
}

// ブレーキ: IN1・IN2 とも H（モータの端子どうしをつなぐ。回生で VM を押し上げない）
void applyBrake(const Wheel& w) {
  ledcWrite(w.chIn1, PWM_MAX);
  ledcWrite(w.chIn2, PWM_MAX);
}

// 弱いブレーキ: IN1・IN2 に同じデューティ（同じタイマなので同時に H → ブレーキ、同時に L → 惰性）。
// いま出している側を先に書く（書き換えの途中の 1 周期に、逆向きが出ないように）
void applyBrakeDuty(const Wheel& w, int permille) {
  uint32_t duty = (uint32_t)lroundf(permille * PWM_MAX / 1000.0f);
  if (duty > PWM_MAX) duty = PWM_MAX;
  if (w.dir > 0) {
    ledcWrite(w.chIn1, duty);
    ledcWrite(w.chIn2, duty);
  } else {
    ledcWrite(w.chIn2, duty);
    ledcWrite(w.chIn1, duty);
  }
}

// 走行モードの 1 輪ぶんの出し方（w.out・w.braking・w.lastNonZero をそろえて書く）
void setDrive(Wheel& w, float permille, uint32_t now) {
  w.out = constrain((int)lroundf(permille), 0, 1000);
  w.braking = false;
  applyOutput(w, w.dir, w.out);
  if (w.out > 0) w.lastNonZero = now;
}

void setBrakeOut(Wheel& w, float permille, uint32_t now) {
  int b = constrain((int)lroundf(permille), 0, 1000);
  w.out = 0;
  w.braking = b > 0;
  applyBrakeDuty(w, b);
  if (b > 0) w.lastNonZero = now;
}

void setCoast(Wheel& w) {
  w.out = 0;
  w.braking = false;
  applyOutput(w, w.dir, 0);
}

bool anyOutput() {
  for (int k = 0; k < 3; k++) {
    if (wheels[k].out > 0 || wheels[k].braking) return true;
  }
  return false;
}

bool canOutput() { return pwr == PWR_OK && !cut; }

// Flash に書いてよいか（出力が 0 で、計測の途中でない）
bool safeToWrite() { return !anyOutput() && runPhase == RUN_IDLE; }

// ======== DualSense の合図 ========

void updateLightbar() {
  if (!pad) return;
  uint32_t c;
  if (pwr == PWR_NO12V) {
    c = 0x505050;  // 白
  } else if (pwr == PWR_LOW || cut) {
    c = 0xa000ff;  // 紫
  } else if (!ready) {
    c = 0xff0000;  // 赤
  } else if (mode == MODE_DRIVE) {
    c = 0x00ff00;  // 緑
  } else {
    c = 0x0000ff;  // 青
  }
  if (c != lastColor) {
    pad->setColorLED((c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff);
    lastColor = c;
  }
}

void updatePlayerLeds() {
  if (pad) pad->setPlayerLEDs(PRESET_LEDS[presetIdx[mode]]);
}

void rumblePulses(int n) {
  if (rumbleLeft > 0 && rumbleIsStrong) return;  // 止めた合図を、ほかの合図で消さない
  rumbleLeft = n;
  rumbleIsStrong = false;
  rumbleNext = millis();
}

// 止める仕組みが働いた: 強く長く 3 回（0.25 秒ずつ、約 1 秒）。2026-12-17 まで 0.3 秒 1 回だったが、床で走らせながらでは気づかなかった
void rumbleStrong() {
  rumbleLeft = 3;
  rumbleIsStrong = true;
  rumbleNext = millis();
}

void buzz() {
  if (rumbleLeft > 0 && rumbleIsStrong) return;  // 止めた合図を、受け付けないの合図で消さない
  rumbleLeft = 0;
  if (pad) pad->playDualRumble(0, 70, 0x40, 0x40);
}

void serviceRumble(uint32_t now) {
  if (!pad || rumbleLeft <= 0 || (int32_t)(now - rumbleNext) < 0) return;
  if (rumbleIsStrong) {
    pad->playDualRumble(0, 250, 0xff, 0xff);
    rumbleNext = now + 400;
  } else {
    pad->playDualRumble(0, 120, 0x90, 0x90);
    rumbleNext = now + 300;
  }
  rumbleLeft--;
}

// ======== 記録（Flash） ========

// 書き足すファイルを開く。起動して最初のときは、計算に使った値の行（B）を先に書く。空きが足りなければ開かない
File openLog(size_t need) {
  if (!fsOk) return File();
  if (LittleFS.usedBytes() + need + FS_MARGIN > LittleFS.totalBytes()) {
    if (!logFull) Serial.println("記録の場所がいっぱい。書かない（d で読み出してから e で消す）");
    logFull = true;
    return File();
  }
  File f = LittleFS.open(LOG_PATH, FILE_APPEND);
  if (!f) {
    Serial.println("記録のファイルを開けない");
    return File();
  }
  if (!bootHeaderDone) {
    f.printf("B,%lu,%.1f,%.2f,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.3f,%.3f,%.3f,%.4f\n", (unsigned long)bootNo, COUNTS_PER_REV,
             WHEEL_D_MM, ROBOT_R_MM, WHEEL_DEG[0], WHEEL_DEG[1], WHEEL_DEG[2], START_V, WARN_V, CUT_V, KFF, KP, KI, ODO_SCALE);
    bootHeaderDone = true;
  }
  return f;
}

// 出来事（止める仕組み・電池）を、Flash に書ける時まで取っておく
void queueEvent(const char* code) {
  if (evqN >= EVQ_MAX) return;
  snprintf(evq[evqN++], sizeof(evq[0]), "E,%lu,%.1f,%s,%.2f\n", (unsigned long)bootNo, millis() / 1000.0f, code, vFilt);
}

// 電圧のあとに値を足す出来事（gap）
void queueEventX(const char* code, const char* extra) {
  if (evqN >= EVQ_MAX) return;
  snprintf(evq[evqN++], sizeof(evq[0]), "E,%lu,%.1f,%s,%.2f,%s\n", (unsigned long)bootNo, millis() / 1000.0f, code, vFilt, extra);
}

void flushEvents() {
  if (evqN == 0 || !safeToWrite()) return;
  File f = openLog(evqN * sizeof(evq[0]));
  if (f) {
    for (int i = 0; i < evqN; i++) f.print(evq[i]);
    f.close();
  }
  evqN = 0;
}

void printLegend() {
  Serial.println("記録の行の見方（距離 mm、角度は度で左回りが +、電圧 V）:");
  Serial.println("  B,起動の番号,1回転のカウント,ホイールの径,R,輪0の角度,輪1,輪2,始めない電圧,注意,電池切れ,KFF,KP,KI（走行の速さの制御）,距離の倍率");
  Serial.println("  R,起動,計測の番号,始めた時刻s,向き(F前 B後 R右 L左),T ms,出した時間ms,強さ%,結果(done 完了 / l1 L1で中断 / stop 止める仕組みで中断),"
                 "走る前の電圧,いちばん下の電圧,T の時点の 右,前,回転,止まった所の 右,前,回転,T の時点の count 輪0,輪1,輪2,止まった所の count 輪0,輪1,輪2");
  Serial.println("  P,起動,計測の番号,始めてからms,count 輪0,輪1,輪2,電圧,段(1 出している 2 ブレーキ 3 惰性)");
  Serial.println("  M,起動,記録の番号,時刻s,右,前,回転,道のりの長さ,いちばん下の電圧（□ で 0 にしてから）,□ からの count 輪0,輪1,輪2");
  Serial.println("  E,起動,時刻s,出来事(watchdog disconnect lock0〜2 reverse0〜2 split0〜2 back0〜2 noedge0〜2 gap serial_s warn cut),電圧");
  Serial.println("    gap のときは続けて: 値が届かなかった ms,届かなくなる前の強さ% 輪0,輪1,輪2,そのあいだの loop の最長の間隔 ms（時刻は届き直したとき）");
}

void dumpLog(bool all) {
  if (!fsOk) {
    Serial.println("Flash の記録が使えない");
    return;
  }
  if (!safeToWrite()) {
    Serial.println("止まってから読む");
    return;
  }
  setReady(false);  // 読み出しのあいだは DualSense の値を読まないので、出さない
  File f = LittleFS.open(LOG_PATH, FILE_READ);
  if (!f) {
    Serial.println("記録はまだ無い");
    return;
  }
  printLegend();
  Serial.println("---- 記録ここから ----");
  char line[200];
  while (f.available()) {
    size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = 0;
    if (all || line[0] != 'P') Serial.println(line);
  }
  f.close();
  Serial.println("---- 記録ここまで ----");
  Serial.printf("Flash: 使っている %u / %u バイト\n", (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
}

void eraseLog(uint32_t now) {
  if (eraseArmedUntil == 0 || (int32_t)(now - eraseArmedUntil) > 0) {
    eraseArmedUntil = now + 5000;
    Serial.println("記録を消すなら、5 秒以内にもう一度 e を送る");
    return;
  }
  eraseArmedUntil = 0;
  if (!fsOk) return;
  if (!safeToWrite()) {
    Serial.println("止まってから消す");
    return;
  }
  LittleFS.remove(LOG_PATH);
  bootHeaderDone = false;
  logFull = false;
  Serial.println("記録を消した");
}

// ======== エンコーダ（k_teleop と同じ） ========

void setupEncoder(int k) {
  Wheel& w = wheels[k];
  int a = YELLOW_IS_A[k] ? w.yellowPin : w.greenPin;
  int b = YELLOW_IS_A[k] ? w.greenPin : w.yellowPin;

  pcnt_config_t ch0 = {};
  ch0.pulse_gpio_num = a;
  ch0.ctrl_gpio_num = b;
  ch0.lctrl_mode = PCNT_MODE_REVERSE;
  ch0.hctrl_mode = PCNT_MODE_KEEP;
  ch0.pos_mode = PCNT_COUNT_DEC;
  ch0.neg_mode = PCNT_COUNT_INC;
  ch0.counter_h_lim = LIMIT;
  ch0.counter_l_lim = -LIMIT;
  ch0.unit = w.unit;
  ch0.channel = PCNT_CHANNEL_0;
  pcnt_unit_config(&ch0);

  pcnt_config_t ch1 = ch0;
  ch1.pulse_gpio_num = b;
  ch1.ctrl_gpio_num = a;
  ch1.pos_mode = PCNT_COUNT_INC;
  ch1.neg_mode = PCNT_COUNT_DEC;
  ch1.channel = PCNT_CHANNEL_1;
  pcnt_unit_config(&ch1);

  // 信号の見張り: 同じ黄・緑を、別の PCNT でも数える。向きに関係なく、変わり目ごとに +1
  pcnt_config_t e0 = {};
  e0.pulse_gpio_num = a;
  e0.ctrl_gpio_num = PCNT_PIN_NOT_USED;
  e0.lctrl_mode = PCNT_MODE_KEEP;
  e0.hctrl_mode = PCNT_MODE_KEEP;
  e0.pos_mode = PCNT_COUNT_INC;
  e0.neg_mode = PCNT_COUNT_INC;
  e0.counter_h_lim = LIMIT;  // ここまで数えると 0 に戻る
  e0.counter_l_lim = -LIMIT;
  e0.unit = EDGE_UNIT[k];
  e0.channel = PCNT_CHANNEL_0;
  pcnt_unit_config(&e0);

  pcnt_config_t e1 = e0;
  e1.pulse_gpio_num = b;
  e1.channel = PCNT_CHANNEL_1;
  pcnt_unit_config(&e1);

  gpio_pullup_en((gpio_num_t)a);
  gpio_pullup_en((gpio_num_t)b);

  pcnt_unit_t units[2] = {w.unit, EDGE_UNIT[k]};
  for (pcnt_unit_t u : units) {
    pcnt_set_filter_value(u, 1000);  // 12.5µs より短いひげを無視する（2 つとも同じにして、数える変わり目をそろえる）
    pcnt_filter_enable(u);
    pcnt_counter_pause(u);
    pcnt_counter_clear(u);
    pcnt_counter_resume(u);
  }
}

// 前に読んでからの、黄・緑の変わり目の数
int32_t readEdges(int k) {
  Wheel& w = wheels[k];
  int16_t raw = 0;
  pcnt_get_counter_value(EDGE_UNIT[k], &raw);
  int32_t d = (int32_t)raw - w.edgeLastRaw;
  if (d < 0) d += LIMIT;  // LIMIT まで数えて 0 に戻った
  w.edgeLastRaw = raw;
  return d;
}

// シリアルの x: 輪2 の count の PCNT を、B 相が H のまま動かないときと同じ数え方にする（on）・戻す（off）。
// A 相の変わり目だけを、B 相を見ずに数える（A が上がると −1、下がると +1）。変わり目を数える PCNT はそのまま
void setSimCut(bool on) {
  pcnt_unit_t u = wheels[2].unit;
  if (on) {
    pcnt_set_mode(u, PCNT_CHANNEL_0, PCNT_COUNT_DEC, PCNT_COUNT_INC, PCNT_MODE_KEEP, PCNT_MODE_KEEP);
    pcnt_set_mode(u, PCNT_CHANNEL_1, PCNT_COUNT_DIS, PCNT_COUNT_DIS, PCNT_MODE_KEEP, PCNT_MODE_KEEP);
  } else {
    pcnt_set_mode(u, PCNT_CHANNEL_0, PCNT_COUNT_DEC, PCNT_COUNT_INC, PCNT_MODE_KEEP, PCNT_MODE_REVERSE);
    pcnt_set_mode(u, PCNT_CHANNEL_1, PCNT_COUNT_INC, PCNT_COUNT_DEC, PCNT_MODE_KEEP, PCNT_MODE_REVERSE);
  }
  simCut = on;
}

void updateEncoder(Wheel& w) {
  int16_t raw = 0;
  pcnt_get_counter_value(w.unit, &raw);
  int32_t d = (int32_t)raw - w.lastRaw;
  if (d < -LIMIT / 2) d += LIMIT;
  if (d > LIMIT / 2) d -= LIMIT;
  w.total += d;
  w.lastRaw = raw;
}

// ======== 3輪オムニの計算 ========

// 機体の動き（右 vx、前 vy、どちらも −1〜1 のスティックの量。rot は左回りが +）から、3 輪の強さ（−1〜1。+ が正転）を出す。
// 輪 i の周速 = −sin(θi)·vx + cos(θi)·vy + R·ω（legacy-code.md）。並進は、倒した量のぶん、いちばん速い輪が 1 になるように合わせる。
// 回転を足して 1 を超える輪があれば、3 輪を同じ比率で縮める（向きを保つ）
void bodyToWheels(float vx, float vy, float r, float w[3]) {
  float t[3];
  float tmax = 0;
  for (int k = 0; k < 3; k++) {
    t[k] = -SN[k] * vx + CS[k] * vy;
    tmax = fmaxf(tmax, fabsf(t[k]));
  }
  float m = sqrtf(vx * vx + vy * vy);
  if (m > 1) m = 1;
  float wmax = 0;
  for (int k = 0; k < 3; k++) {
    float tt = (tmax > 1e-4f) ? t[k] * m / tmax : 0;
    w[k] = tt + ROT_SCALE * r;
    wmax = fmaxf(wmax, fabsf(w[k]));
  }
  if (wmax > 1) {
    for (int k = 0; k < 3; k++) w[k] /= wmax;
  }
}

// 3 輪の周速 → 機体の動き の行列（周速 = M × (右, 前, R·回転) の M の逆行列）
void computeMinv() {
  float m[3][3];
  for (int k = 0; k < 3; k++) {
    float a = WHEEL_DEG[k] * (float)M_PI / 180.0f;
    SN[k] = sinf(a);
    CS[k] = cosf(a);
    m[k][0] = -SN[k];
    m[k][1] = CS[k];
    m[k][2] = 1.0f;
  }
  float det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
              m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  MINV[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det;
  MINV[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / det;
  MINV[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det;
  MINV[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / det;
  MINV[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det;
  MINV[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / det;
  MINV[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det;
  MINV[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / det;
  MINV[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det;
  mmPerCount = (float)M_PI * WHEEL_D_MM / COUNTS_PER_REV * ODO_SCALE;
}

void integratePose(Pose& p, float dx, float dy, float dth) {
  float a = p.th + dth / 2;
  p.x += dx * cosf(a) - dy * sinf(a);
  p.y += dx * sinf(a) + dy * cosf(a);
  p.th += dth;
  p.path += sqrtf(dx * dx + dy * dy);
}

// オドメトリ: 前の回からの 3 輪の count の変化を機体の動きに直して足す（□ で 0 にした所が原点、そのときの前が +Y）
void odoUpdate() {
  float s[3];
  for (int k = 0; k < 3; k++) {
    Wheel& w = wheels[k];
    s[k] = (w.total - w.odoLast) * mmPerCount;
    w.odoLast = w.total;
  }
  if (s[0] == 0 && s[1] == 0 && s[2] == 0) return;
  float dx = MINV[0][0] * s[0] + MINV[0][1] * s[1] + MINV[0][2] * s[2];
  float dy = MINV[1][0] * s[0] + MINV[1][1] * s[1] + MINV[1][2] * s[2];
  float dth = (MINV[2][0] * s[0] + MINV[2][1] * s[1] + MINV[2][2] * s[2]) / ROBOT_R_MM;
  integratePose(odo, dx, dy, dth);
  if (runPhase != RUN_IDLE) integratePose(runPose, dx, dy, dth);
}

float deg(float rad) { return rad * 180.0f / (float)M_PI; }

// ======== 止める ========

void setReady(bool r) { ready = r; }

void captureT(uint32_t now) {
  if (tCaptured) return;
  poseT = runPose;
  for (int k = 0; k < 3; k++) cT[k] = wheels[k].total - runBase[k];
  runTActual = now - runStart;
  tCaptured = true;
}

// 全部の輪をすぐ止め（惰性）、スティックを中央に戻すまで出さない。計測の途中なら、記録だけ続けて終える
void stopAll() {
  uint32_t now = millis();
  if (runPhase == RUN_OUT) {
    captureT(now);
    if (!runResult) runResult = "stop";
  }
  for (int k = 0; k < 3; k++) {
    Wheel& w = wheels[k];
    w.out = 0;
    w.braking = false;
    applyOutput(w, w.dir, 0);
    w.lockSince = 0;
    w.reverseSince = 0;
    spd[k].tgt = 0;
    spd[k].integ = 0;
  }
  stopHoldUntil = now;  // L1 を離したあとの止めにいく途中でも、やめて惰性にする
  if (runPhase == RUN_OUT || runPhase == RUN_BRAKE) {
    runPhase = RUN_TAIL;
    tailEnd = now + TAIL_MS;
  }
  digitalWrite(LED_PIN, LOW);
  setReady(false);
}

void stopAndLatch(const char* why, bool rumble, const char* code) {
  stopAll();
  Serial.printf("止めた: %s。スティックを中央に戻すまで出さない\n", why);
  if (rumble) rumbleStrong();
  queueEvent(code);
}

// ======== 電池 ========

float vbatFromMv(float mv) { return VBAT_K * mv / 1000.0f + VBAT_B; }

void sampleVbat(uint32_t now) {
  uint32_t sum = 0;
  for (int i = 0; i < 4; i++) sum += analogReadMilliVolts(VBAT_PIN);
  vInst = vbatFromMv(sum / 4.0f);
  if (!vInit) {
    vFilt = vInst;
    vInit = true;
  } else {
    float dt = (float)(now - lastVSample);
    vFilt += (vInst - vFilt) * dt / (V_TAU_MS + dt);
  }
  lastVSample = now;
  pwmScale = (vFilt > PWM_REF_V) ? PWM_REF_V / vFilt : 1.0f;
  if (anyOutput() && vInst < vMinDrive) vMinDrive = vInst;
}

void updatePower(uint32_t now) {
  if (vFilt < VBAT_ON_V) {
    onSince = 0;
    if (pwr != PWR_NO12V) {
      pwr = PWR_NO12V;
      stopAll();
      warned = false;
      cut = false;
      warnSince = cutSince = 0;
      Serial.printf("12V が無い（%.2fV）。モータに出さない\n", vFilt);
    }
    return;
  }
  if (pwr == PWR_NO12V) {
    if (onSince == 0) onSince = now;
    if (now - onSince >= V_ON_MS) {
      setReady(false);
      if (vFilt >= START_V) {
        pwr = PWR_OK;
        Serial.printf("12V が来た: %.2fV。出せる（スティックを中央に戻してから）\n", vFilt);
      } else {
        pwr = PWR_LOW;
        startOkSince = 0;
        Serial.printf("12V が来た: %.2fV。電池が少ないので出さない（%.1fV 以上が 1 秒続けば出せる）\n", vFilt, START_V);
      }
    }
    return;
  }
  if (pwr == PWR_LOW) {
    if (vFilt >= START_V) {
      if (startOkSince == 0) startOkSince = now;
      if (now - startOkSince >= V_ON_MS) {
        pwr = PWR_OK;
        setReady(false);
        Serial.printf("電圧が %.2fV になった。出せる（スティックを中央に戻してから）\n", vFilt);
      }
    } else {
      startOkSince = 0;
    }
    return;
  }
  // PWR_OK: 出しているあいだと、止めてから LV_AFTER_MS までだけ判定する
  if (cut) return;
  bool judging = anyOutput() || (lastOutputMs != 0 && now - lastOutputMs <= LV_AFTER_MS);
  if (!judging) {
    warnSince = cutSince = 0;
    return;
  }
  if (vFilt < CUT_V) {
    if (cutSince == 0) cutSince = now;
    if (now - cutSince >= LV_HOLD_MS) {
      cut = true;
      char why[160];  // 日本語は1文字 3 バイト
      snprintf(why, sizeof(why), "電池切れ（%.2fV。%.1fV 未満が 2 秒）。入れ直すまで出さない", vFilt, CUT_V);
      stopAndLatch(why, true, "cut");
      return;
    }
  } else {
    cutSince = 0;
  }
  if (!warned && vFilt < WARN_V) {
    if (warnSince == 0) warnSince = now;
    if (now - warnSince >= LV_HOLD_MS) {
      warned = true;
      lastWarnRumble = now;
      rumblePulses(2);
      queueEvent("warn");
      Serial.printf("電池の注意: %.2fV（%.1fV 未満が 2 秒）。そろそろ終える\n", vFilt, WARN_V);
    }
  } else {
    warnSince = 0;
  }
}

// ======== DualSense ========

void onConnected(ControllerPtr ctl) {
  if (pad != nullptr) {
    Serial.println("2台目は使わない");
    return;
  }
  pad = ctl;
  haveData = false;
  lastData = millis();
  gapThisWindow = 0;
  maxGap = 0;
  sx = sy = rot = 0;
  l1 = false;
  lastBtn = 0xffff;  // つないだときに押していたボタンは、離して押し直すまで受けない
  lastMisc = 0xffff;
  lastDpad = 0xff;
  setReady(false);
  lastColor = 0xffffffff;
  updateLightbar();
  updatePlayerLeds();
  ctl->playDualRumble(0, 150, 0x80, 0x40);
  Serial.printf("つながった: %s\n", ctl->getModelName().c_str());
}

void onDisconnected(ControllerPtr ctl) {
  if (ctl != pad) return;
  pad = nullptr;  // 先に外す（切れていくコントローラに指示を送らない）
  l1 = false;
  sx = sy = rot = 0;
  rumbleLeft = 0;
  stopAndLatch("DualSense が切れた", false, "disconnect");
}

float axisToUnit(int32_t v) {
  int32_t a = abs(v);
  if (a <= STICK_DEADZONE) return 0;
  float m = (float)(a - STICK_DEADZONE) / (512 - STICK_DEADZONE);
  if (m > 1) m = 1;
  return v > 0 ? m : -m;
}

void readSticks() {
  // 左スティック: 中央からの距離で不感帯をとる（向きは保つ）
  float lx = (float)pad->axisX();
  float ly = -(float)pad->axisY();  // 上が +
  float mag = sqrtf(lx * lx + ly * ly);
  if (mag <= STICK_DEADZONE) {
    sx = sy = 0;
  } else {
    float m = (mag - STICK_DEADZONE) / (512 - STICK_DEADZONE);
    if (m > 1) m = 1;
    sx = lx / mag * m;
    sy = ly / mag * m;
    // 真上・真下・真横から SNAP_DEG 以内なら、そろえる（手でまっすぐ倒しきれなくても、まっすぐ走る）
    float snap = sinf(SNAP_DEG * (float)M_PI / 180.0f);
    if (fabsf(lx) <= snap * mag) {
      sx = 0;
      sy = (ly > 0) ? m : -m;
    } else if (fabsf(ly) <= snap * mag) {
      sy = 0;
      sx = (lx > 0) ? m : -m;
    }
  }
  rot = -axisToUnit(pad->axisRX());  // 左に倒すと + （左回り）
}

bool sticksCentered() { return sx == 0 && sy == 0 && rot == 0; }

// いまのモードの上限・強さを文字にする（走行は mm/s、計測は %）
const char* presetText() {
  static char s[32];
  if (mode == MODE_DRIVE) {
    snprintf(s, sizeof(s), "上限 %.0f mm/s", DRIVE_MMPS[presetIdx[MODE_DRIVE]]);
  } else {
    snprintf(s, sizeof(s), "強さ %d%%", PRESETS[presetIdx[MODE_MEASURE]] / 10);
  }
  return s;
}

void switchMode() {
  mode = (mode == MODE_DRIVE) ? MODE_MEASURE : MODE_DRIVE;
  stopAll();
  updatePlayerLeds();
  rumblePulses(1);
  Serial.printf("%s にした（%s）。スティックを中央に戻すまで出さない\n", mode == MODE_DRIVE ? "走行モード" : "計測モード", presetText());
}

void changePreset(int d) {
  int& i = presetIdx[mode];
  int ni = constrain(i + d, 0, 3);
  if (ni == i) {
    buzz();
    return;
  }
  i = ni;
  updatePlayerLeds();
  rumblePulses(i + 1);  // 段の数だけ短く振動する（床で LED を見なくても段が分かる。2026-12-17）
  Serial.println(presetText());
}

void resetOdo() {
  if (anyOutput()) {
    buzz();
    Serial.println("□: 止まってから（L1 を離してから）");
    return;
  }
  odo = {0, 0, 0, 0};
  for (int k = 0; k < 3; k++) odoBase[k] = wheels[k].total;
  vMinDrive = 99.0f;
  rumblePulses(1);
  Serial.println("□: オドメトリを 0 にした（ここが出発点、いまの前が +Y）");
}

void writeMark(uint32_t now) {
  if (anyOutput()) {
    buzz();
    Serial.println("△: 止まってから（L1 を離してから）");
    return;
  }
  markNo++;
  long c[3];
  for (int k = 0; k < 3; k++) c[k] = (long)(wheels[k].total - odoBase[k]);
  Serial.printf("記録 %lu: 右 %+.0f mm、前 %+.0f mm、回転 %+.1f°、道のり %.0f mm、いちばん下の電圧 %.2f V、count %ld/%ld/%ld\n",
                (unsigned long)markNo, odo.x, odo.y, deg(odo.th), odo.path, vMinDrive, c[0], c[1], c[2]);
  File f = openLog(160);
  if (f) {
    f.printf("M,%lu,%lu,%.1f,%.1f,%.1f,%.2f,%.1f,%.2f,%ld,%ld,%ld\n", (unsigned long)bootNo, (unsigned long)markNo, now / 1000.0f,
             odo.x, odo.y, deg(odo.th), odo.path, vMinDrive, c[0], c[1], c[2]);
    f.close();
    rumblePulses(1);
  } else {
    buzz();
  }
}

void readPad(uint32_t now) {
  if (!pad || !pad->isConnected() || !pad->hasData()) return;  // hasData は新しい値が届いたときだけ真
  if (muting) {                                               // w: 届いても読まない
    mutedSinceData = true;
    return;
  }

  uint32_t gap = now - lastData;
  if (gap > gapThisWindow) gapThisWindow = gap;
  if (haveData && !mutedSinceData && gap >= GAP_LOG_MS) {
    Serial.printf("DualSense の値が %lu ms 届かなかった（その前の強さ %d/%d/%d%%、loop の最長 %lu ms）\n", (unsigned long)gap,
                  dutyAtData[0], dutyAtData[1], dutyAtData[2], (unsigned long)loopMaxSinceData);
    if (gapLogged < GAP_LOG_MAX) {
      char extra[48];
      snprintf(extra, sizeof(extra), "%lu,%d,%d,%d,%lu", (unsigned long)gap, dutyAtData[0], dutyAtData[1], dutyAtData[2],
               (unsigned long)loopMaxSinceData);
      queueEventX("gap", extra);
      gapLogged++;
    }
  }
  lastData = now;
  haveData = true;
  mutedSinceData = false;
  loopMaxSinceData = 0;
  for (int k = 0; k < 3; k++) dutyAtData[k] = wheels[k].braking ? 0 : wheels[k].dir * wheels[k].out / 10;

  readSticks();
  l1 = pad->l1();

  uint16_t btn = pad->buttons();
  uint16_t pressed = btn & ~lastBtn;  // 押した瞬間だけ
  lastBtn = btn;
  uint16_t misc = pad->miscButtons();
  uint16_t mpressed = misc & ~lastMisc;
  lastMisc = misc;
  uint8_t dp = pad->dpad();
  uint8_t dpressed = dp & ~lastDpad;
  lastDpad = dp;

  if (runPhase != RUN_IDLE) return;  // 計測で走っているあいだは、ボタンを受けない（L1 だけ見る）

  if (mpressed & MISC_BUTTON_START) {
    switchMode();
    return;
  }
  if (dpressed & DPAD_UP) changePreset(+1);
  if (dpressed & DPAD_DOWN) changePreset(-1);
  if (mode == MODE_DRIVE) {
    if (pressed & BUTTON_X) resetOdo();     // □
    if (pressed & BUTTON_Y) writeMark(now); // △
  } else {
    if (pressed & BUTTON_X) {
      pendingStart = 0;  // □ 0.4 秒
    } else if (pressed & BUTTON_Y) {
      pendingStart = 1;  // △ 0.6 秒
    } else if (pressed & BUTTON_B) {
      pendingStart = 2;  // ○ 0.9 秒
    }
  }
}

// ======== 走行モード（速さの制御。2026-12-17 足した） ========
// 前は「スティックの量 → そのままデューティ」（開ループ）だった。床で、30% では荷重で回りださない輪があり（ロック保護で止まる）、
// 3 輪の速さがそろわずに弧を描き、離すと惰性で曲がった。いまは輪ごとにエンコーダで測った速さを指令に合わせる。

// CTL_MS ごと: 3 輪の速さ（count/s）を、SPD_N 回前の total との差から出す
void updateSpeeds(uint32_t now) {
  histI = (histI + 1) % (SPD_N + 1);
  int old = (histI + 1) % (SPD_N + 1);  // いちばん古い
  for (int k = 0; k < 3; k++) {
    SpeedCtl& c = spd[k];
    c.hist[histI] = wheels[k].total;
    c.histT[histI] = now;
    uint32_t span = now - c.histT[old];
    c.meas = (span > 0) ? (float)(c.hist[histI] - c.hist[old]) * 1000.0f / span : 0;
  }
}

// 起動のときと、total を書き換えたとき（r）: 窓をいまの total でうめる
void resetSpeeds(uint32_t now) {
  for (int k = 0; k < 3; k++) {
    for (int i = 0; i <= SPD_N; i++) {
      spd[k].hist[i] = wheels[k].total;
      spd[k].histT[i] = now;
    }
    spd[k].meas = 0;
  }
}

// 3 輪とも指令を 0 にして惰性
void coastAll() {
  for (int k = 0; k < 3; k++) {
    spd[k].tgt = 0;
    spd[k].integ = 0;
    setCoast(wheels[k]);
  }
}

// 速くしているか（指令との差がいちばん大きい輪が、同じ向きのまま速くなる）
bool speedingUp(const float want[3]) {
  int km = 0;
  float maxD = -1;
  for (int k = 0; k < 3; k++) {
    float d = fabsf(want[k] - spd[k].tgt);
    if (d > maxD) {
      maxD = d;
      km = k;
    }
  }
  return want[km] * spd[km].tgt >= 0 && fabsf(want[km]) > fabsf(spd[km].tgt);
}

// 3 輪の指令の速さを want へ近づける。いちばん差の大きい輪が rate（count/s²）で動くように、3 輪を同じ割合で動かす
// （輪ごとに別々に近づけると、途中で 3 輪の比がくずれて曲がる）
void rampTargets(const float want[3], float rate, float dtS) {
  float maxD = 0;
  for (int k = 0; k < 3; k++) maxD = fmaxf(maxD, fabsf(want[k] - spd[k].tgt));
  float step = rate * dtS;
  float f = (maxD > step) ? step / maxD : 1.0f;
  for (int k = 0; k < 3; k++) spd[k].tgt += (want[k] - spd[k].tgt) * f;
}

// 1 輪ぶん: 測った速さを、指令の速さ spd[k].tgt に合わせる。
// 出すのは指令の向きへ押すときだけ。弱めたいときは、指令の向きに回っていればブレーキ（逆向きには出さない。回生と大きな電流を避ける）。
// allowDrive が false（L1 を離したあと）は、ブレーキか惰性だけ
void speedWheel(int k, bool allowDrive, uint32_t now, float dtS) {
  Wheel& w = wheels[k];
  SpeedCtl& c = spd[k];
  float m = c.meas;
  int s = (c.tgt >= MIN_CPS) ? 1 : (c.tgt <= -MIN_CPS ? -1 : 0);
  if (s != c.lastS) {
    c.integ = 0;
    c.lastS = s;
  }

  if (w.split) {
    // 信号の見張り: 1 本切れた輪は、測った速さが使えない。指令の向きへ見込み（＋切れる前の積分）だけで出す。弱めるとき・0 のときは惰性
    c.integ = 0;
    if (s != 0 && allowDrive) {
      if (w.dir != s) {
        // 向きを変える: 回っているか分からないので、惰性で STOP_WAIT_MS 待ってから
        if (now - w.lastNonZero < STOP_WAIT_MS) {
          setCoast(w);
          return;
        }
        w.dir = s;
      }
      setDrive(w, KFF * fabsf(c.tgt) + c.hold, now);
    } else {
      setCoast(w);
    }
    return;
  }

  if (s == 0) {
    // 指令が 0: 回っていればブレーキで止め、止まったら惰性
    if (fabsf(m) >= STOP_CPS) {
      setBrakeOut(w, 1000, now);
    } else {
      setCoast(w);
    }
    return;
  }

  float e = c.tgt - m;
  float push = s * (KFF * c.tgt + KP * e + c.integ);  // 指令の向きへ押したい強さ（‰）。負なら弱めたい
  // 積分: 出しきっているとき・ブレーキしきっているときは、その先へは積まない
  bool satPush = push >= 1000 && s * e > 0;
  bool satBrake = push <= -1000 && s * e < 0;
  if (!satPush && !satBrake) {
    float di = KI * e * dtS;
    // 回りだしていない輪（荷重で動かない）: 回りだすまでは BREAK_RATE で強くする
    if (fabsf(m) < STOP_CPS && s * e > 0) di = s * fmaxf(fabsf(di), BREAK_RATE * dtS);
    c.integ = constrain(c.integ + di, -1000.0f, 1000.0f);
  }

  if (push > 0 && allowDrive) {
    if (w.dir != s) {
      if (s * m <= -STOP_CPS) {  // まだ逆に回っている: ブレーキで止めてから向きを変える
        setBrakeOut(w, 1000, now);
        return;
      }
      w.dir = s;
    }
    setDrive(w, push, now);
  } else if (push < 0 && s * m >= STOP_CPS) {
    setBrakeOut(w, -push, now);  // 指令より速い: ブレーキで弱める
  } else {
    setCoast(w);
  }
}

// 走行モードの 1 回ぶん（CTL_MS ごと）。go = L1 を押していて出してよい
void driveStep(bool go, uint32_t now, float dtS) {
  float want[3] = {0, 0, 0};
  if (go) {
    float u[3];
    bodyToWheels(sx, sy, rot, u);
    float full = DRIVE_MMPS[presetIdx[MODE_DRIVE]] / mmPerCount;  // 上限の周速（count/s）
    for (int k = 0; k < 3; k++) want[k] = u[k] * full;
    stopHoldUntil = now + STOP_HOLD_MS;
  }
  bool active = go || (canOutput() && (int32_t)(stopHoldUntil - now) > 0);
  if (active && !go) {
    // L1 を離したあと: 指令が 0 になって 3 輪とも止まったら、待たずに惰性にする
    bool rest = true;
    for (int k = 0; k < 3; k++) {
      if (spd[k].tgt != 0 || fabsf(spd[k].meas) >= STOP_CPS) rest = false;
    }
    if (rest) {
      stopHoldUntil = now;
      active = false;
    }
  }
  if (!active) {
    coastAll();
    return;
  }
  float rate = !go ? STOP_MMPS2 : (speedingUp(want) ? ACCEL_MMPS2 : DECEL_MMPS2);
  rampTargets(want, rate / mmPerCount, dtS);
  for (int k = 0; k < 3; k++) speedWheel(k, go, now, dtS);
}

// 0.1 秒ごと: 1輪ぶんのロック保護と向きの見張り。止めたら true
bool checkWheel(int k, uint32_t now) {
  Wheel& w = wheels[k];
  char why[200];  // 日本語は1文字 3 バイト
  char code[16];

  // ロック保護: 出しているのに回らない
  // （1 本切れた輪は count が伸びないが、変わり目が多ければ回っている。少しの変わり目は、止められた軸の震えかもしれないので数えない）
  bool turning = w.split && w.winEdges >= SPLIT_EDGES;
  if (w.out >= LOCK_DUTY && abs(w.cps) < LOCK_CPS && !turning) {
    if (w.lockSince == 0) w.lockSince = now;
    if (now - w.lockSince >= LOCK_MS) {
      snprintf(why, sizeof(why), "輪%d で、出しているのにエンコーダが回らない（軸が止められている、またはエンコーダが数えていない）", k);
      snprintf(code, sizeof(code), "lock%d", k);
      stopAndLatch(why, true, code);
      return true;
    }
  } else {
    w.lockSince = 0;
  }

  // 向きの見張り: 出している向きと逆に回っている
  if (w.out >= LOCK_DUTY && !w.split && w.dir * w.cps <= -REVERSE_CPS) {
    if (w.reverseSince == 0) w.reverseSince = now;
    if (now - w.reverseSince >= REVERSE_MS) {
      snprintf(why, sizeof(why), "輪%d で、出している向きとエンコーダの向きが逆（YELLOW_IS_A か、モータの赤・白）", k);
      snprintf(code, sizeof(code), "reverse%d", k);
      stopAndLatch(why, true, code);
      return true;
    }
  } else {
    w.reverseSince = 0;
  }

  return false;
}

// ======== 計測モード ========

bool wheelsAtRest(uint32_t now) {
  for (int k = 0; k < 3; k++) {
    const Wheel& w = wheels[k];
    if (w.out != 0 || w.braking || abs(w.cps) >= STOP_CPS || now - w.lastNonZero < STOP_WAIT_MS) return false;
  }
  return true;
}

// 左スティックの向き（いちばん倒した軸）。倒しが足りなければ −1
int stickDir() {
  if (fabsf(sy) >= fabsf(sx)) {
    if (fabsf(sy) < DIR_MIN) return -1;
    return sy > 0 ? 0 : 1;  // 前・後
  }
  if (fabsf(sx) < DIR_MIN) return -1;
  return sx > 0 ? 2 : 3;  // 右・左
}

void addSample(uint32_t now) {
  if (vInst < vMinRun) vMinRun = vInst;
  lastSampleMs = now;
  if (nSamples >= MAX_SAMPLES) return;
  Sample& s = samples[nSamples++];
  s.t = (uint16_t)(now - runStart);
  s.ph = (uint8_t)runPhase;
  s.cv = (uint16_t)lroundf(fmaxf(vInst, 0) * 100);
  for (int k = 0; k < 3; k++) s.c[k] = wheels[k].total - runBase[k];
}

void tryStartRun(int idx, uint32_t now, bool fresh) {
  const char* why = nullptr;
  int d = stickDir();
  if (!canOutput()) {
    why = "出せない状態（12V が無い、電池が少ない）";
  } else if (!ready || !fresh) {
    why = "スティックを中央に戻してから";
  } else if (!l1) {
    why = "L1 を押しながら";
  } else if (d < 0) {
    why = "左スティックを前・後・右・左のどれかへ 7 割以上倒したまま";
  } else if (!wheelsAtRest(now)) {
    why = "輪が止まってから";
  }
  if (why) {
    Serial.printf("計測を始めない: %s\n", why);
    buzz();
    return;
  }

  runNo++;
  runDir = d;
  runT = RUN_T_MS[idx];
  runLevel = PRESETS[presetIdx[MODE_MEASURE]];
  runResult = nullptr;
  tCaptured = false;
  runPose = {0, 0, 0, 0};
  nSamples = 0;
  vRest = vFilt;
  vMinRun = vInst;
  for (int k = 0; k < 3; k++) runBase[k] = wheels[k].total;
  runStart = now;
  runPhase = RUN_OUT;

  // 向きと強さを、上げ方をせずにいきなり出す
  float t[3];
  bodyToWheels(DIR_X[d], DIR_Y[d], 0, t);
  for (int k = 0; k < 3; k++) {
    Wheel& w = wheels[k];
    int v = (int)lroundf(t[k] * runLevel);
    w.lockSince = 0;
    w.reverseSince = 0;
    if (v != 0) w.dir = (v > 0) ? +1 : -1;
    w.out = abs(v);
    applyOutput(w, w.dir, w.out);
    if (w.out > 0) w.lastNonZero = now;
  }
  digitalWrite(LED_PIN, HIGH);
  addSample(now);
  Serial.printf("計測 %lu を始めた: %s %.1f 秒 強さ %d%%（輪0/輪1/輪2 = %d/%d/%d%%）\n", (unsigned long)runNo, DIR_NAME[d],
                runT / 1000.0f, runLevel / 10, wheels[0].dir * wheels[0].out / 10, wheels[1].dir * wheels[1].out / 10,
                wheels[2].dir * wheels[2].out / 10);
}

// 出し終える（時間がたった、または L1 を離した）: ブレーキをかける
void endOutput(uint32_t now, const char* result) {
  captureT(now);
  runResult = result;
  for (int k = 0; k < 3; k++) {
    Wheel& w = wheels[k];
    w.out = 0;
    w.braking = true;
    applyBrake(w);
    w.lastNonZero = now;
  }
  brakeStart = now;
  tailEnd = now + TAIL_MS;
  runPhase = RUN_BRAKE;
  digitalWrite(LED_PIN, LOW);
  addSample(now);
}

const char* resultName(const char* r) {
  if (!r) return "?";
  if (strcmp(r, "done") == 0) return "完了";
  if (strcmp(r, "l1") == 0) return "L1 を離して中断";
  return "止める仕組みで中断";
}

void finishRun(uint32_t now) {
  setReady(false);  // 書き込みのあいだ DualSense の値を読まないので、先に出せない状態にする
  int32_t cE[3];
  for (int k = 0; k < 3; k++) cE[k] = wheels[k].total - runBase[k];
  Pose e = runPose;
  if (!runResult) runResult = "stop";

  Serial.printf("計測 %lu: %s %.1f 秒 強さ %d%%（%s）\n", (unsigned long)runNo, DIR_NAME[runDir], runT / 1000.0f, runLevel / 10,
                resultName(runResult));
  Serial.printf("  T の時点（%lu ms）: 前 %+.0f mm、右 %+.0f mm、回転 %+.1f°\n", (unsigned long)runTActual, poseT.y, poseT.x,
                deg(poseT.th));
  Serial.printf("  止まった所: 前 %+.0f mm、右 %+.0f mm、回転 %+.1f°\n", e.y, e.x, deg(e.th));
  Serial.printf("  電圧: 走る前 %.2f V、いちばん下 %.2f V\n", vRest, vMinRun);

  File f = openLog(256 + (size_t)nSamples * 56);
  if (f) {
    f.printf("R,%lu,%lu,%.1f,%c,%lu,%lu,%d,%s,%.2f,%.2f,%.1f,%.1f,%.2f,%.1f,%.1f,%.2f,%ld,%ld,%ld,%ld,%ld,%ld\n",
             (unsigned long)bootNo, (unsigned long)runNo, runStart / 1000.0f, DIR_CODE[runDir], (unsigned long)runT,
             (unsigned long)runTActual, runLevel / 10, runResult, vRest, vMinRun, poseT.x, poseT.y, deg(poseT.th), e.x, e.y,
             deg(e.th), (long)cT[0], (long)cT[1], (long)cT[2], (long)cE[0], (long)cE[1], (long)cE[2]);
    for (int i = 0; i < nSamples; i++) {
      const Sample& s = samples[i];
      f.printf("P,%lu,%lu,%u,%ld,%ld,%ld,%.2f,%u\n", (unsigned long)bootNo, (unsigned long)runNo, (unsigned)s.t, (long)s.c[0],
               (long)s.c[1], (long)s.c[2], s.cv / 100.0f, (unsigned)s.ph);
    }
    f.close();
    Serial.printf("  Flash に記録した（%d 行）\n", nSamples + 1);
  }
  runPhase = RUN_IDLE;
  rumblePulses(1);
}

// 計測の途中の 1 回ぶん
void runStep(uint32_t now) {
  if (now - lastSampleMs >= SAMPLE_MS) addSample(now);
  if (runPhase == RUN_OUT) {
    if (!l1) {
      endOutput(now, "l1");
      Serial.println("L1 を離したので止めた");
    } else if (now - runStart >= runT) {
      endOutput(now, "done");
    } else {
      for (int k = 0; k < 3; k++) {
        Wheel& w = wheels[k];
        applyOutput(w, w.dir, w.out);  // 電圧が変わると PWM の上限が変わるので出し直す
        if (w.out > 0) w.lastNonZero = now;
      }
    }
  } else if (runPhase == RUN_BRAKE) {
    for (int k = 0; k < 3; k++) wheels[k].lastNonZero = now;
    if (now - brakeStart >= BRAKE_MS) {
      for (int k = 0; k < 3; k++) {
        Wheel& w = wheels[k];
        w.braking = false;
        applyOutput(w, w.dir, 0);  // IN1・IN2 とも L（惰性）
        w.lastNonZero = now;
      }
      runPhase = RUN_TAIL;
    }
  } else if (runPhase == RUN_TAIL) {
    if ((int32_t)(now - tailEnd) >= 0) finishRun(now);
  }
}

// ======== シリアル ========

void printHelp() {
  Serial.println("DualSense: オプション = 走行 ⇔ 計測、L1 = デッドマン、十字キーの上下 = 走行の上限（250/450/650/900 mm/s）・計測の強さ（30/50/70/100%）");
  Serial.println("  走行: 左スティック = 動く、右スティックの左右 = 回る、□ = オドメトリを 0、△ = 位置を記録");
  Serial.println("  計測: L1 ＋ 左スティックを倒したまま □ 0.4 秒 / △ 0.6 秒 / ○ 0.9 秒");
  Serial.println("シリアル: s 止める / w 値を 1 秒読まない / r count とオドメトリを 0 / d 記録 / a 記録を全部 / e 記録を消す（2 回） / h 説明 / "
                 "x 輪2 の緑が切れたまね（USB だけ。もう一度で戻す）");
}

void handleSerial(uint32_t now) {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 's':
      case 'S':
        stopAndLatch("s を受けた", false, "serial_s");
        break;
      case 'w':
      case 'W':
        muting = true;
        muteUntil = now + MUTE_MS;
        Serial.println("w: DualSense の値を 1 秒読まない");
        break;
      case 'r':
      case 'R':
        if (runPhase != RUN_IDLE) {
          Serial.println("r: 計測の途中なので受けない");
          break;
        }
        for (int k = 0; k < 3; k++) {
          wheels[k].total = 0;
          wheels[k].lastTotal = 0;
          wheels[k].odoLast = 0;
          odoBase[k] = 0;
        }
        resetSpeeds(now);
        odo = {0, 0, 0, 0};
        Serial.println("3輪の count とオドメトリを 0 に戻した");
        break;
      case 'd':
        dumpLog(false);
        break;
      case 'a':
        dumpLog(true);
        break;
      case 'e':
        eraseLog(now);
        break;
      case 'h':
        printHelp();
        break;
      case 'x':
        if (!simCut && pwr != PWR_NO12V) {
          Serial.println("x: 12V が来ているので受けない（USB だけのときに使う）");
          break;
        }
        setSimCut(!simCut);
        Serial.println(simCut ? "x: 輪2 の B 相（緑）が切れたまねをする。輪2 を手で回すと「信号が 1 本切れた」と出ればよい。もう一度 x で戻す"
                              : "x: 輪2 の数え方を元に戻した");
        break;
      default:
        break;  // 改行など
    }
  }
}

const char* batName() {
  if (pwr == PWR_NO12V) return "no12v";
  if (pwr == PWR_LOW) return "low";
  if (cut) return "cut";
  if (warned) return "warn";
  return "ok";
}

// ======== setup・loop ========

void setup() {
  Serial.begin(115200);
  delay(500);

  // 先に PWM を 0 で用意してからピンにつなぐ（つないだ瞬間に H が出ないように）。3輪ぶん
  for (int k = 0; k < 3; k++) {
    Wheel& w = wheels[k];
    ledcSetup(w.chIn1, PWM_FREQ, PWM_BITS);
    ledcSetup(w.chIn2, PWM_FREQ, PWM_BITS);
    ledcWrite(w.chIn1, 0);
    ledcWrite(w.chIn2, 0);
    ledcAttachPin(w.in1Pin, w.chIn1);
    ledcAttachPin(w.in2Pin, w.chIn2);
  }
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  for (int k = 0; k < 3; k++) setupEncoder(k);
  computeMinv();

  analogReadResolution(12);
  analogSetPinAttenuation(VBAT_PIN, ADC_11db);  // 0〜約3.1V を読む設定（まっすぐ読めるのは約 2.45V まで）

  Preferences prefs;
  prefs.begin("m_drive", false);
  bootNo = prefs.getUInt("boot", 0) + 1;
  prefs.putUInt("boot", bootNo);
  prefs.end();

  fsOk = LittleFS.begin(true);  // 初めては Flash の記録の場所を作る（数秒かかる）

  BP32.setup(&onConnected, &onDisconnected);
  BP32.enableVirtualDevice(false);  // タッチパッドをマウスとして扱わない

  Serial.printf("m_drive（起動 %lu 回目）: 3輪オムニの走行と計測。いまは走行モード、走行の上限 %.0f mm/s、計測の強さ 30%%\n",
                (unsigned long)bootNo, DRIVE_MMPS[0]);
  Serial.printf("走行の速さの制御: KFF %.3f、KP %.3f、KI %.3f（‰ と count/s）\n", KFF, KP, KI);
  printHelp();
  for (int k = 0; k < 3; k++) {
    Serial.printf("輪%d: 向き %.0f°、エンコーダの A相 %s（GPIO%d）\n", k, WHEEL_DEG[k], YELLOW_IS_A[k] ? "黄" : "緑",
                  YELLOW_IS_A[k] ? wheels[k].yellowPin : wheels[k].greenPin);
  }
  Serial.printf("R %.1f mm、ホイールの径 %.1f mm、1 回転 %.0f カウント、距離の倍率 %.3f（1 カウント %.4f mm）\n", ROBOT_R_MM, WHEEL_D_MM,
                COUNTS_PER_REV, ODO_SCALE, mmPerCount);
  Serial.printf("電池: 始めない %.1fV 未満、注意 %.1fV、電池切れ %.1fV（出しているあいだ 2 秒）。PWM の上限 %.1fV 相当\n", START_V, WARN_V,
                CUT_V, PWM_REF_V);
  if (fsOk) {
    Serial.printf("Flash の記録: 使っている %u / %u バイト\n", (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
  } else {
    Serial.println("Flash の記録が使えない（記録しないで動く）");
  }
  Serial.println("DualSense の PS ボタンを押す（つながらなければ、クリエイト＋PS を長押ししてペアリング）");

  uint32_t now = millis();
  sampleVbat(now);
  resetSpeeds(now);
  lastCtl = now;
}

void loop() {
  static uint32_t lastPrint = 0;
  static uint32_t lastNag = 0;
  static uint32_t gapWindowStart = 0;
  static uint32_t lastLoopT = 0;

  BP32.update();
  uint32_t now = millis();
  if (lastLoopT != 0 && now - lastLoopT > loopMaxSinceData) loopMaxSinceData = now - lastLoopT;
  lastLoopT = now;
  for (int k = 0; k < 3; k++) {
    Wheel& w = wheels[k];
    updateEncoder(w);
    if (w.total < w.winMin) w.winMin = w.total;
    if (w.total > w.winMax) w.winMax = w.total;
  }
  odoUpdate();

  if (now - lastVSample >= V_SAMPLE_MS) {
    sampleVbat(now);
    updatePower(now);
    if (simCut && pwr != PWR_NO12V) {
      setSimCut(false);
      Serial.println("x: 12V が来たので、輪2 の数え方を元に戻した");
    }
  }

  if (muting && (int32_t)(now - muteUntil) >= 0) {
    muting = false;
    Serial.println("w: 値を読むのに戻した");
  }
  readPad(now);
  handleSerial(now);

  // 指令ウォッチドッグ: 最後に値が届いてからの時間だけを見る
  bool fresh = (pad != nullptr) && haveData && (now - lastData <= WATCHDOG_MS);
  if (pad && !fresh && ready) {
    char why[128];  // 日本語は1文字 3 バイト
    snprintf(why, sizeof(why), "ウォッチドッグ（DualSense の値が %lu ms 届かない）", (unsigned long)(now - lastData));
    stopAndLatch(why, false, "watchdog");
  }
  if (!canOutput() && anyOutput() && runPhase == RUN_IDLE) stopAll();

  // スティックを中央に戻したら出せるようにする
  if (!ready && fresh && canOutput()) {
    if (sticksCentered()) {
      setReady(true);
      Serial.println(mode == MODE_DRIVE ? "準備よし（走行: L1 を押しながら左スティックで走る）"
                                        : "準備よし（計測: L1 ＋ 左スティックを倒したまま □ / △ / ○）");
    } else if (now - lastNag >= 2000) {
      Serial.println("スティックを中央に戻すまで出さない");
      lastNag = now;
    }
  }

  // 速さ（CTL_MS ごと。計測のあいだも数え続ける）
  bool ctlTick = (now - lastCtl >= CTL_MS);
  float dtS = 0;
  if (ctlTick) {
    dtS = fminf((now - lastCtl) / 1000.0f, 0.05f);
    lastCtl = now;
    updateSpeeds(now);
  }

  // 出す
  if (runPhase != RUN_IDLE) {
    runStep(now);
  } else if (mode == MODE_DRIVE) {
    bool go = ready && fresh && l1 && canOutput();
    if (ctlTick) driveStep(go, now, dtS);
  } else {
    coastAll();
    if (pendingStart >= 0) tryStartRun(pendingStart, now, fresh);
  }
  pendingStart = -1;
  if (anyOutput()) lastOutputMs = now;

  // 0.1 秒ごと: エンコーダの速さ、保護の判定、表示
  if (now - lastPrint >= 100) {
    int32_t span = (int32_t)(now - lastPrint);
    for (int k = 0; k < 3; k++) {
      Wheel& w = wheels[k];
      w.winCount = w.total - w.lastTotal;
      w.winEdges = readEdges(k);
      int32_t winSpan = w.winMax - w.winMin;
      w.winMin = w.winMax = w.total;  // 次の窓は、いまの値から
      w.cps = w.winCount * 1000 / span;
      w.lastTotal = w.total;
      // 起動して最初に回ったとき: 信号の見張りの PCNT に、黄・緑が届いているか（届いていなければ、見張りは働かない）
      if (!w.edgeChecked && !simCut && abs(w.winCount) >= 50) {
        w.edgeChecked = true;
        if (w.winEdges * 2 < abs(w.winCount)) {
          char code[16];
          snprintf(code, sizeof(code), "noedge%d", k);
          Serial.printf("輪%d: 信号の見張りが変わり目を数えていない（count %ld、変わり目 %ld）。見張りは働かない\n", k,
                        (long)w.winCount, (long)w.winEdges);
          queueEvent(code);
        }
      }
      // 信号の見張り: 変わり目は数えているのに count が 1 つの値の近くから動かない → 1 本切れた。合えば戻った
      // （bad は幅 2 以下、good は count の伸び 6 以上なので、両方が真にはならない）
      if (w.winEdges >= SPLIT_EDGES) {
        bool bad = winSpan <= SPLIT_SPAN;
        bool good = 2 * abs(w.winCount) >= w.winEdges;
        if (bad != w.split && (bad || good)) {
          w.split = bad;
          SpeedCtl& c = spd[k];
          if (bad) {
            c.hold = fabsf(c.integWin);  // この窓の始めの積分（この窓のあいだに膨らんだぶんは入れない）
            c.integ = 0;
          } else {
            c.integ = (c.tgt >= 0 ? 1 : -1) * c.hold;  // 切れていたあいだの強さから続ける（急に弱まらない）
            c.hold = 0;
          }
          Serial.printf(bad ? "輪%d: エンコーダの信号が 1 本切れた（0.1 秒で変わり目 %ld、count %+ld、幅 %ld）。見込みだけで回す\n"
                            : "輪%d: エンコーダの信号が戻った（0.1 秒で変わり目 %ld、count %+ld、幅 %ld）。ふつうの制御に戻す\n",
                        k, (long)w.winEdges, (long)w.winCount, (long)winSpan);
          if (splitLogged < SPLIT_LOG_MAX) {
            char code[16];
            snprintf(code, sizeof(code), bad ? "split%d" : "back%d", k);
            queueEvent(code);
            splitLogged++;
          }
        }
      }
    }
    lastPrint = now;
    for (int k = 0; k < 3; k++) spd[k].integWin = spd[k].integ;

    for (int k = 0; k < 3; k++) {
      if (checkWheel(k, now)) break;  // 1つで止めたら、ほかは見なくてよい（全部止めた）
    }

    if (now - gapWindowStart >= 1000) {
      maxGap = gapThisWindow;
      gapThisWindow = 0;
      gapWindowStart = now;
    }

    if (runPhase == RUN_IDLE) {  // 計測で走っているあいだは表示しない（時間を正確にするため）
      if (pad) {
        Serial.printf(
            "mode:%s,L1:%d,stick:%d/%d/%d,%s:%d,tgt:%ld/%ld/%ld,duty:%d/%d/%d,brk:%d%d%d,count:%ld/%ld/%ld,cps:%ld/%ld/%ld,v:%.2f,"
            "bat:%s,lim:%d,gap:%lu,ready:%d,odo:%.0f/%.0f/%.1f\n",
            mode == MODE_DRIVE ? "drive" : "measure", l1 ? 1 : 0, (int)lroundf(sx * 100), (int)lroundf(sy * 100),
            (int)lroundf(rot * 100), mode == MODE_DRIVE ? "max_mmps" : "level",
            mode == MODE_DRIVE ? (int)DRIVE_MMPS[presetIdx[MODE_DRIVE]] : PRESETS[presetIdx[MODE_MEASURE]] / 10,
            (long)lroundf(spd[0].tgt), (long)lroundf(spd[1].tgt), (long)lroundf(spd[2].tgt),
            wheels[0].dir * wheels[0].out / 10, wheels[1].dir * wheels[1].out / 10, wheels[2].dir * wheels[2].out / 10,
            wheels[0].braking ? 1 : 0, wheels[1].braking ? 1 : 0, wheels[2].braking ? 1 : 0,
            (long)wheels[0].total, (long)wheels[1].total, (long)wheels[2].total, (long)wheels[0].cps, (long)wheels[1].cps,
            (long)wheels[2].cps, vFilt, batName(), (int)lroundf(pwmScale * 100), (unsigned long)maxGap, ready ? 1 : 0, odo.x,
            odo.y, deg(odo.th));
      } else if (now - lastNag >= 1000) {
        Serial.printf("（未接続）mode:%s,count:%ld/%ld/%ld,cps:%ld/%ld/%ld,v:%.2f,bat:%s,odo:%.0f/%.0f/%.1f\n",
                      mode == MODE_DRIVE ? "drive" : "measure", (long)wheels[0].total, (long)wheels[1].total,
                      (long)wheels[2].total, (long)wheels[0].cps, (long)wheels[1].cps, (long)wheels[2].cps, vFilt, batName(),
                      odo.x, odo.y, deg(odo.th));
        lastNag = now;
      }
    }
  }

  flushEvents();
  if (warned && !cut && now - lastWarnRumble >= WARN_REPEAT_MS) {
    rumblePulses(2);
    lastWarnRumble = now;
  }
  serviceRumble(now);
  updateLightbar();
  delay(runPhase != RUN_IDLE ? 1 : 5);
}
