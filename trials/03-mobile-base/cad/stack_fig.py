"""組み上がりの図（横から・上から）。中央板・基板・柱・ゴミ箱の板・ゴミ箱の重なりを見せる。

    uv run python stack_fig.py   → fig/stack.svg

値は params.py から（ゴミ箱は参考値）。ゴミ箱の板・止め・柱の形は bin_plate.py。
"""

import math
import sys
from pathlib import Path

import params as P

HERE = Path(__file__).parent

BIN_BOTTOM_R, BIN_FLAT_R, BIN_TOP_R, BIN_H = P.BIN_BOTTOM_R, P.BIN_FLAT_R, P.BIN_TOP_R, P.BIN_H
# 高さ（床から）
Z_CP0 = P.MOUNT_Z
Z_CP1 = Z_CP0 + P.PLATE_T
Z_BOARD0 = Z_CP1 + P.BOARD_SPACER
Z_BOARD1 = Z_BOARD0 + P.BOARD_T
Z_PARTS = Z_BOARD1 + P.TALLEST  # いちばん高い部品（仮。C1）
Z_AIR = Z_PARTS + 10.0
POST_L = P.POST_L
Z_BP0 = Z_CP1 + POST_L
Z_BP1 = Z_BP0 + P.BIN_PLATE_T
Z_BIN1 = Z_BP1 + BIN_H
STOP_H = P.STOP_H
STOP_IN = BIN_BOTTOM_R + P.STOP_GAP  # 止めの内側（ゴミ箱の底の外径 + すきま）
STOP_OUT = P.STOP_R_OUT
PW = P.POST_W / 2  # 柱の断面の半分（四角）
HALF = P.PLATE_SIZE / 2


def svg():
    W, H = 1180, 760
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">', f'<rect width="{W}" height="{H}" fill="#fff"/>']
    font = "font-family=\"'Yu Gothic','Meiryo',sans-serif\""
    t = lambda x, y, s, size=11, extra="": out.append(f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" {font} {extra}>{s}</text>')
    t(20, 30, "組み上がりの形（中央板・柱・ゴミ箱の板）", 18, 'font-weight="bold"')
    t(20, 50, "中央板（いま刷る板）にゴミ箱を直に載せるのではない。柱 4 本で持ち上げた「ゴミ箱の板」に載せ、四隅の止めで横にずれないようにする。値は仮のものを含む。", 11, 'fill="#444"')

    # --- 左: 横から（四隅の柱を通る断面を、前から見た形） ---
    s, ox, base = 1.55, 300, 700
    X = lambda x: ox + x * s
    Z = lambda z: base - z * s
    box = lambda x0, z0, x1, z1, sty: out.append(f'<rect x="{X(x0):.1f}" y="{Z(z1):.1f}" width="{(x1 - x0) * s:.1f}" height="{(z1 - z0) * s:.1f}" {sty}/>')
    t(40, 80, "横から見た図", 14, 'font-weight="bold"')
    out.append(f'<line x1="30" y1="{Z(0):.1f}" x2="{X(150):.1f}" y2="{Z(0):.1f}" stroke="#222" stroke-width="2"/>')
    t(34, Z(0) + 16, "床", 11)
    # ホイール（左右に 1 輪ずつ見える形で）
    for cx in (-P.R * math.cos(math.radians(30)), P.R * math.cos(math.radians(30))):
        out.append(f'<circle cx="{X(cx):.1f}" cy="{Z(P.WHEEL_D / 2):.1f}" r="{P.WHEEL_D / 2 * s:.1f}" fill="#4a4a4a" fill-opacity="0.85" stroke="#222"/>')
    box(-70, P.GROUND_MOTOR, 70, P.MOUNT_Z - P.FLANGE_T - 2, 'fill="#c8c8c8" fill-opacity="0.6" stroke="#555"')
    t(X(0), Z(40) + 4, "モータ（板の下）", 11, 'text-anchor="middle"')
    box(-HALF, Z_CP0, HALF, Z_CP1, 'fill="#f4c46a" stroke="#8a6410"')
    t(X(HALF) + 8, Z((Z_CP0 + Z_CP1) / 2) + 4, f"中央板（いま刷る板、170mm）床から {Z_CP0:.0f}〜{Z_CP1:.0f}", 11, 'fill="#8a6410"')
    box(-P.BOARD_W / 2, Z_BOARD0, P.BOARD_W / 2, Z_BOARD1, 'fill="#3d9a6a" stroke="#1d5a3a"')
    box(-P.BOARD_W / 2, Z_BOARD1, P.BOARD_W / 2, Z_PARTS, 'fill="#3d9a6a" fill-opacity="0.15" stroke="#1d5a3a" stroke-dasharray="4 3"')
    t(X(0), Z((Z_BOARD1 + Z_PARTS) / 2) + 4, "基板と部品", 11, 'text-anchor="middle" fill="#1d5a3a"')
    t(X(HALF) + 8, Z(Z_BOARD0) + 4, f"基板 {Z_BOARD0:.0f}（スペーサ 10mm）", 11, 'fill="#1d5a3a"')
    for px in (-75, 75):
        box(px - PW, Z_CP1, px + PW, Z_BP0, 'fill="#e8a040" stroke="#222"')
    t(X(-75) - 6, Z((Z_CP1 + Z_BP0) / 2), "柱", 11, 'text-anchor="end"')
    t(X(HALF) + 8, Z((Z_CP1 + Z_BP0) / 2) - 14, f"柱 {POST_L:.0f}mm（四隅。PLA で刷る）", 11, 'fill="#444"')
    box(-HALF, Z_BP0, HALF, Z_BP1, 'fill="#a070d0" fill-opacity="0.7" stroke="#5a2a80"')
    t(X(HALF) + 8, Z((Z_BP0 + Z_BP1) / 2) + 4, f"ゴミ箱の板（170mm）{Z_BP0:.0f}〜{Z_BP1:.0f}", 11, 'fill="#5a2a80"')
    # ゴミ箱（台形）
    out.append(f'<path d="M{X(-BIN_BOTTOM_R):.1f},{Z(Z_BP1):.1f} L{X(BIN_BOTTOM_R):.1f},{Z(Z_BP1):.1f} L{X(BIN_TOP_R):.1f},{Z(Z_BIN1):.1f} L{X(-BIN_TOP_R):.1f},{Z(Z_BIN1):.1f} Z" fill="#555" fill-opacity="0.12" stroke="#333"/>')
    t(X(0), Z((Z_BP1 + Z_BIN1) / 2), "ゴミ箱（No.335）", 13, 'text-anchor="middle"')
    t(X(0), Z((Z_BP1 + Z_BIN1) / 2) + 18, "底 約 Ø180、上 約 Ø220", 11, 'text-anchor="middle" fill="#444"')
    # 止め: 四隅（45°）にあるので、前から見ると中心から STOP_IN × cos45 の所に、ゴミ箱の手前と奥に重なって見える
    c45 = math.cos(math.radians(45))
    for sx in (-1, 1):
        x0, x1 = sorted((sx * STOP_IN * c45, sx * STOP_OUT * c45))
        box(x0, Z_BP1, x1, Z_BP1 + STOP_H, 'fill="#a070d0" fill-opacity="0.8" stroke="#5a2a80"')
    t(X(-STOP_IN * c45) - 6, Z(Z_BP1 + STOP_H) - 4, "止め（四隅）", 11, 'text-anchor="end" fill="#5a2a80"')
    t(X(HALF) + 8, Z(Z_BIN1) + 4, f"ゴミ箱の上の縁 {Z_BIN1:.0f}", 11, 'fill="#444"')

    # --- 右: 上から（ゴミ箱の板） ---
    s2, cx, cy = 1.65, 900, 330
    U = lambda x: cx + x * s2
    V = lambda y: cy - y * s2
    t(730, 80, "上から見た図（ゴミ箱の板の高さ）", 14, 'font-weight="bold"')
    r = P.PLATE_CORNER_R
    out.append(f'<rect x="{U(-HALF):.1f}" y="{V(HALF):.1f}" width="{2 * HALF * s2:.1f}" height="{2 * HALF * s2:.1f}" rx="{r * s2:.1f}" fill="#a070d0" fill-opacity="0.25" stroke="#5a2a80" stroke-width="1.5"/>')
    out.append(f'<circle cx="{cx}" cy="{cy}" r="{BIN_TOP_R * s2:.1f}" fill="none" stroke="#333" stroke-dasharray="6 4"/>')
    out.append(f'<circle cx="{cx}" cy="{cy}" r="{BIN_BOTTOM_R * s2:.1f}" fill="#555" fill-opacity="0.18" stroke="#333" stroke-width="1.5"/>')
    out.append(f'<circle cx="{cx}" cy="{cy}" r="{BIN_FLAT_R * s2:.1f}" fill="none" stroke="#333" stroke-dasharray="2 3"/>')
    for px, py in P.POSTS:
        out.append(f'<rect x="{U(px - PW):.1f}" y="{V(py + PW):.1f}" width="{2 * PW * s2:.1f}" height="{2 * PW * s2:.1f}" fill="#e8a040" fill-opacity="0.5" stroke="#222" stroke-dasharray="3 2"/>')
        out.append(f'<circle cx="{U(px):.1f}" cy="{V(py):.1f}" r="{P.HEAD_D / 2 * s2:.1f}" fill="#fff" stroke="#222"/>')
        a = math.atan2(py, px)
        # 止め: ゴミ箱の底の外で、柱より内側の弧
        a0, a1 = a - math.radians(P.STOP_HALF_DEG), a + math.radians(P.STOP_HALF_DEG)
        r0, r1 = STOP_IN, STOP_OUT
        d = (f"M{U(r0 * math.cos(a0)):.1f},{V(r0 * math.sin(a0)):.1f} A{r0 * s2:.1f},{r0 * s2:.1f} 0 0 0 {U(r0 * math.cos(a1)):.1f},{V(r0 * math.sin(a1)):.1f} "
             f"L{U(r1 * math.cos(a1)):.1f},{V(r1 * math.sin(a1)):.1f} A{r1 * s2:.1f},{r1 * s2:.1f} 0 0 1 {U(r1 * math.cos(a0)):.1f},{V(r1 * math.sin(a0)):.1f} Z")
        out.append(f'<path d="{d}" fill="#a070d0" stroke="#5a2a80"/>')
    t(cx, cy - 6, "ゴミ箱の底（約 Ø180）", 12, 'text-anchor="middle"')
    t(cx, cy + 12, "が板の上に載る", 12, 'text-anchor="middle"')
    t(cx, V(-BIN_TOP_R) + 16, "破線: ゴミ箱の上の縁（約 Ø220）", 10, 'text-anchor="middle" fill="#444"')
    t(cx, V(BIN_TOP_R) - 14, "四隅: 止め（紫）、柱（橙の破線、板の下）とねじ", 11, 'text-anchor="middle" fill="#5a2a80"')
    notes = [
        "・板は四角（170mm）。丸い底からはみ出す四隅に、柱と止めを置く。",
        "・基板が板の真ん中を占めるので、柱は四隅にしか立てられない（notes.md）。",
        "・ゴミ箱は止めの内側に置くだけ。持ち上げれば外れる（中身を捨てるため）。",
        "・ゴミ箱に穴をあけたり、接着したりしない。",
    ]
    for k, n in enumerate(notes):
        t(730, 560 + k * 20, n, 11)
    out.append("</svg>")
    return "\n".join(out)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    (HERE / "fig").mkdir(exist_ok=True)
    (HERE / "fig" / "stack.svg").write_text(svg(), encoding="utf-8")
    print(f"高さ: 中央板 {Z_CP0}〜{Z_CP1}、基板 {Z_BOARD0}、部品 〜{Z_PARTS:.0f}、空き 〜{Z_AIR:.0f}、ゴミ箱の板 {Z_BP0}〜{Z_BP1}、ゴミ箱の上の縁 {Z_BIN1}")
    print("→ fig/stack.svg")
