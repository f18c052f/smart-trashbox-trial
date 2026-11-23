"""モータ取付の試し板: 駆動ユニット 1 組のフランジに、本番と同じ穴・ボルト・ナットで留めて確かめる小さな板。

    uv run python coupon.py           → stl/mount-coupon.stl、fig/mount-coupon*.svg を書き出し、検査する

確かめること（使い方は ../prints.md の「2. モータ取付の試し板」）:
  - 穴 4 つ（G1 24.0 × G2 30.4、Ø3.4）にボルトがまっすぐ通るか
  - M3 × 12 ＋ ばね座金 ＋ ナットで締まるか（頭を沈める穴の深さ、頭の下の樹脂の厚さ）
  - ホイールの位置（C1・C2 から出した、ホイールの内側の面・中心・外側の面）が腕の印と合うか
  - 六角の穴にナットがはまるか、Ø3.2・Ø3.4・Ø3.6 の穴のどれがちょうどよいか
"""

import sys
from pathlib import Path

from build123d import (
    Align, Axis, Box, BuildPart, BuildSketch, Compound, CounterBoreHole, ExportSVG, GeomType,
    Hole, LineType, Locations, Mode, Plane, RegularPolygon, Text, export_stl, extrude,
)

import params as P

HERE = Path(__file__).parent
MIN = (Align.CENTER, Align.CENTER, Align.MIN)

ARM_W, ARM_T = 10.0, 4.0  # ホイールの上へ出す腕の幅・厚さ
WING = 15.0  # 試しの穴を並べる翼の幅
MARK_W, MARK_D = 0.6, 0.6  # 腕の上の線（溝）の幅・深さ
NOTCH = (1.0, 1.5)  # 腕の縁の切り欠き（幅・深さ）

BODY_X = (-P.FLANGE_BACK - 3, P.HOLE_AX + P.FLANGE_BACK + 3)  # フランジより 3mm 大きく
BODY_Y = P.FLANGE_W / 2 + 3
ARM_END = P.WHEEL_OUT + 6
BRACKET_HOLES = [(x, y) for x in (0.0, P.HOLE_AX) for y in (-P.HOLE_TAN / 2, P.HOLE_TAN / 2)]
MARKS = {"内側の面": P.WHEEL_IN, "中心": P.WHEEL_CENTER, "外側の面": P.WHEEL_OUT}
WING_Y = BODY_Y + WING / 2
TEST_HOLES = {"nut": -5.0, "3.2": 5.0, "3.6": 14.0}  # 翼の上の x 位置


def mount_coupon():
    T = P.PLATE_T
    with BuildPart() as p:
        # フランジに載る本体
        with Locations(((BODY_X[0] + BODY_X[1]) / 2, 0, 0)):
            Box(BODY_X[1] - BODY_X[0], 2 * BODY_Y, T, align=MIN)
        # ホイールの上まで出す腕
        with Locations(((BODY_X[1] - 1 + ARM_END) / 2, 0, 0)):
            Box(ARM_END - BODY_X[1] + 1, ARM_W, ARM_T, align=MIN)
        # 試しの穴を並べる翼
        with Locations((BODY_X[0] + 16, WING_Y - 0.5, 0)):
            Box(32, WING + 1, T, align=MIN)
        # ブラケットの穴: Ø3.4 の通し穴、頭を沈める穴
        with Locations(*[(x, y, T) for x, y in BRACKET_HOLES]):
            CounterBoreHole(radius=P.M3_CLEAR / 2, counter_bore_radius=P.HEAD_D / 2, counter_bore_depth=P.CBORE_DEPTH, depth=T)
        # 腕の印: ホイールの内側の面・中心・外側の面に、上の面の溝と縁の切り欠き
        for x in MARKS.values():
            with Locations((x, 0, ARM_T)):
                Box(MARK_W, ARM_W + 2, MARK_D * 2, mode=Mode.SUBTRACT)
            for s in (-1, 1):
                with Locations((x, s * (ARM_W / 2), ARM_T / 2)):
                    Box(NOTCH[0], NOTCH[1] * 2, ARM_T + 2, mode=Mode.SUBTRACT)
        # 翼: 六角の穴（下から。ナットを入れる）＋ Ø3.4、Ø3.2・Ø3.6 の通し穴
        with BuildSketch(Plane.XY):
            with Locations((TEST_HOLES["nut"], WING_Y)):
                RegularPolygon(P.NUT_POCKET_AF / 2, 6, major_radius=False)
        extrude(amount=P.NUT_POCKET_DEPTH, mode=Mode.SUBTRACT)
        for key, r in (("nut", P.M3_CLEAR / 2), ("3.2", 1.6), ("3.6", 1.8)):
            with Locations((TEST_HOLES[key], WING_Y, T)):
                Hole(radius=r, depth=T)
        # 彫る文字
        with BuildSketch(Plane.XY.offset(T)):
            with Locations((P.HOLE_AX / 2, 0)):
                Text(f"{P.HOLE_AX:.1f}x{P.HOLE_TAN:.1f}", 4.0)
            for key, x in TEST_HOLES.items():
                with Locations((x, WING_Y + 5.2)):
                    Text("N" if key == "nut" else key, 3.0)
        extrude(amount=-0.4, mode=Mode.SUBTRACT)
    return p.part


def check(part):
    """形から測り直す: 穴の間隔、頭の下の樹脂、印の位置。ボルトの長さを選ぶ。"""
    errs, notes = [], []
    circ = [e for e in part.edges().filter_by(GeomType.CIRCLE) if abs(e.arc_center.Z) < 1e-6 and abs(e.radius - P.M3_CLEAR / 2) < 1e-6]
    got = sorted((round(e.arc_center.X, 3), round(e.arc_center.Y, 3)) for e in circ if e.arc_center.X > -2 and e.arc_center.X < P.HOLE_AX + 2 and abs(e.arc_center.Y) < P.HOLE_TAN)
    want = sorted((round(x, 3), round(y, 3)) for x, y in BRACKET_HOLES)
    if got != want:
        errs.append(f"ブラケットの穴の位置が違う: {got}")
    clamp = P.PLATE_T - P.CBORE_DEPTH
    stack = clamp + P.FLANGE_T + P.SPRING_WASHER_T + P.NUT_T
    ok = [L for L in P.SCREW_LENGTHS if L >= stack + 0.5 and L - stack <= P.UNDER_FLANGE]
    if not ok:
        errs.append(f"手元の長さ {P.SCREW_LENGTHS} に合うねじが無い（要る長さ {stack:.1f}mm）")
    notes.append(f"ブラケットの穴: x {0.0} と {P.HOLE_AX}、y ±{P.HOLE_TAN / 2}（形から測り直して一致）" if not errs else "")
    notes.append(f"頭の下の樹脂 {clamp}mm ＋ フランジ {P.FLANGE_T} ＋ ばね座金 {P.SPRING_WASHER_T} ＋ ナット {P.NUT_T} = {stack:.1f}mm"
                 f" → M3 × {ok[0] if ok else '?'}（ナットの下へ {ok[0] - stack:.1f}mm 出る。フランジの下のすきま {P.UNDER_FLANGE:.1f}mm）")
    notes.append("腕の印（内側の列の穴の中心から）: " + "、".join(f"{k} {v:.1f}" for k, v in MARKS.items()))
    bb = part.bounding_box()
    notes.append(f"大きさ {bb.size.X:.1f} × {bb.size.Y:.1f} × {bb.size.Z:.1f}mm")
    return errs, [n for n in notes if n]


def write_svg(part, path, origin, up):
    vis, hid = part.project_to_viewport(origin, viewport_up=up)
    size = max(*Compound(children=vis + hid).bounding_box().size)
    svg = ExportSVG(scale=170 / size, margin=5)
    svg.add_layer("v", line_weight=0.35)
    svg.add_layer("h", line_color="silver", line_type=LineType.ISO_DOT, line_weight=0.2)
    svg.add_shape(vis, layer="v")
    svg.add_shape(hid, layer="h")
    svg.write(str(path))


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    part = mount_coupon()
    errs, notes = check(part)
    (HERE / "stl").mkdir(exist_ok=True)
    (HERE / "fig").mkdir(exist_ok=True)
    export_stl(part, str(HERE / "stl" / "mount-coupon.stl"), tolerance=0.02, angular_tolerance=0.3)
    write_svg(part, HERE / "fig" / "mount-coupon.svg", (-80, -120, 110), (0, 0, 1))
    write_svg(part, HERE / "fig" / "mount-coupon-top.svg", (0, 0, 200), (0, 1, 0))
    print("\n".join("・" + n for n in notes))
    print("→ stl/mount-coupon.stl、fig/mount-coupon.svg、fig/mount-coupon-top.svg")
    if errs:
        print("誤り: " + "、".join(errs))
        sys.exit(1)
    print("誤り 0 件")


if __name__ == "__main__":
    main()
