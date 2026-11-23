"""穴合わせゲージ: ブラケットの取付穴の中心距離（G1・G2）を、はめて確かめる小さな棒。

    uv run python gauge.py            → stl/hole-gauge.stl を書き出し、突起の間隔を確かめる
    uv run python gauge.py --svg DIR  → DIR に確かめ用の図（hole-gauge.svg）も書き出す

使い方は ../measure.md の「穴合わせゲージ」。
"""

import sys
from pathlib import Path

from build123d import (
    Align, Axis, Box, BuildPart, BuildSketch, Compound, Cylinder, ExportSVG, GeomType,
    LineType, Location, Locations, Mode, Plane, Text, chamfer, export_stl, extrude,
)

HERE = Path(__file__).parent

# 突起の中心距離の候補 [mm]。0.4mm おき
G1 = [22.4, 22.8, 23.2, 23.6, 24.0, 24.4]  # 軸の向き（内側の列 ↔ 外側の列）。参考値 22.9、定規で 24
G2 = [29.2, 29.6, 30.0, 30.4, 30.8]  # 横の向き（同じ列の左右）。参考値 29.6、定規で 30

W, T = 8.0, 2.4  # 棒の幅・厚さ
END = 5.0  # 突起の中心 → 棒の端
COLLAR = (2.9, 1.2)  # 根元の太い段（径・高さ）。ねじ山の無い穴（Ø3.2 前後）にだけ入る
PIN = (2.3, 2.0)  # 先の細い段（径・高さ）。M3 のねじ山の穴（谷の径 約 2.5）にも入る
TIP = 0.3  # 先の面取り
FONT, ENGRAVE = 4.0, 0.4  # 数字の高さ・彫る深さ
PITCH = 13.0  # 並べるときの棒の間隔


def bar(s: float):
    """突起 2 つの中心距離が s の棒。突起を上にして刷る。"""
    label = f"{s:.1f}"
    top = T + COLLAR[1] + PIN[1]
    with BuildPart() as p:
        Box(s + 2 * END, W, T, align=(Align.CENTER, Align.CENTER, Align.MIN))
        for x in (-s / 2, s / 2):
            with Locations((x, 0, T)):
                Cylinder(COLLAR[0] / 2, COLLAR[1], align=(Align.CENTER, Align.CENTER, Align.MIN))
            with Locations((x, 0, T + COLLAR[1])):
                Cylinder(PIN[0] / 2, PIN[1], align=(Align.CENTER, Align.CENTER, Align.MIN))
        tips = p.edges().filter_by(GeomType.CIRCLE).filter_by_position(Axis.Z, top - 0.01, top + 0.01)
        chamfer(tips, TIP)
        # 突起の側の面（選ぶときに読む）
        with BuildSketch(Plane.XY.offset(T)):
            Text(label, FONT, align=(Align.CENTER, Align.CENTER))
        extrude(amount=-ENGRAVE, mode=Mode.SUBTRACT)
        # 台に当たる面（はめたときに上から読む）。下から見て読める向き
        with BuildSketch(Plane(origin=(0, 0, 0), x_dir=(1, 0, 0), z_dir=(0, 0, -1))):
            Text(label, FONT, align=(Align.CENTER, Align.CENTER))
        extrude(amount=-ENGRAVE, mode=Mode.SUBTRACT)
    return p.part


def pin_spacing(part) -> float:
    """刷る形から、突起の先の円の中心距離を測り直す（書いた数字と合うか）。"""
    top = max(e.arc_center.Z for e in part.edges().filter_by(GeomType.CIRCLE))
    xs = sorted({round(e.arc_center.X, 3) for e in part.edges().filter_by(GeomType.CIRCLE) if abs(e.arc_center.Z - top) < 0.01})
    return xs[-1] - xs[0]


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    parts, errs = [], []
    for col, values in enumerate((G1, G2)):
        for row, s in enumerate(values):
            b = bar(s)
            got = pin_spacing(b)
            if abs(got - s) > 1e-6:
                errs.append(f"{s}: 突起の間隔が {got:.3f}")
            parts.append(b.moved(Location((col * 50, row * PITCH, 0))))
    allp = Compound(children=parts)
    bb = allp.bounding_box()
    out = HERE / "stl"
    out.mkdir(exist_ok=True)
    export_stl(allp, str(out / "hole-gauge.stl"), tolerance=0.03, angular_tolerance=0.5)
    print(f"棒 {len(parts)} 本（G1 {len(G1)}・G2 {len(G2)}）、全体 {bb.size.X:.1f} × {bb.size.Y:.1f} × {bb.size.Z:.1f}mm → stl/hole-gauge.stl")
    print(f"突起: 根元 Ø{COLLAR[0]} × {COLLAR[1]}mm、先 Ø{PIN[0]} × {PIN[1]}mm。突起の間隔を形から測り直した: " + ("すべて数字どおり" if not errs else "、".join(errs)))

    if "--svg" in sys.argv:
        d = Path(sys.argv[sys.argv.index("--svg") + 1])
        vis, hid = allp.project_to_viewport((60, -120, 140), viewport_up=(0, 0, 1))
        size = max(*Compound(children=vis + hid).bounding_box().size)
        svg = ExportSVG(scale=170 / size, margin=5)
        svg.add_layer("v", line_weight=0.4)
        svg.add_layer("h", line_color="silver", line_type=LineType.ISO_DOT, line_weight=0.2)
        svg.add_shape(vis, layer="v")
        svg.add_shape(hid, layer="h")
        svg.write(str(d / "hole-gauge.svg"))
    sys.exit(1 if errs else 0)


if __name__ == "__main__":
    main()
