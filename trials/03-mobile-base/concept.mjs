#!/usr/bin/env node
// 03 駆動ベースの概略（計画用・使い捨て）。
// 参考値と仮の値で形と置き場所を描き、成り立つかを数字で確かめる。
//   node concept.mjs  → concept-top.svg・concept-side.svg・measure-side.svg・measure-top.svg を書き出し、検査を表示する
// 本番の形は CAD（plan.md の「図面・モデルの作り方」）で、採寸（measure.md）のあとに作る。この図は捨てる。

import { writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));

// ---------------------------------------------------------------------------
// 値。出どころ: 参 = docs/inherited/reference-measurements.md、仕 = hardware.md、
//      01 = trials/01-circuit/perfboard、仮 = ここで置いた値（採寸のあとで決め直す）
// ---------------------------------------------------------------------------
const V = {
  wheelD: 57.9, // 参 ホイール外径
  wheelW: 23.4, // 参 ホイール幅
  mountZ: 60.0, // 参 取付面 → 接地点（鉛直）
  R: 115, // 仮 中心 → ホイールの中心面。モータの後ろ同士が当たらない値（採寸 D で決め直す）
  faceToWheel: 15.7, // 参 ギヤボックス端面 → ホイールの中心面
  wheelToRear: 81.6, // 参 ホイールの中心面 → モータの後端（93.3 − 23.4/2）
  motorR: 18.5, // 仕 ギヤボックス Ø37
  motorZ: [17, 56], // 仮 モータの胴の高さの範囲（採寸 B）
  hubR: 14, // 仕 ハブのフランジ Ø28
  flangeLen: 43.1, flangeW: 40, flangeT: 3.2, // 参 ブラケット
  plateT: 2.5, // 仮 ブラケットの立ち上がりの厚さ
  bracketLowZ: 19.8, // 参 ブラケットの最下点（床から、導出）
  holeAx: 22.9, holeTan: 29.6, // 参 穴の中心距離（軸方向 × 接線方向）
  outerRow: 26, // 仮 ホイールの中心面 → 外側の穴の列（採寸 C）
  podT: 6, cpT: 6, // 仮 板の厚さ
  podA: [52, 97], podP: 31, // 仮 モータ台の範囲（軸方向）と半幅
  cpFlat: 80, // 仮 中央板の、各輪の向きの縁（中心からの距離）
  bed: 170, // A1 mini 180 から、縁に 5mm ずつ残す
  board: { w: 90, h: 150, holeIn: 4, spacer: 10, t: 1.2, tallest: 27, air: 10 }, // 01（tallest・holeIn は仮）
  standoff: 50, // 仮 ゴミ箱の板を支える金属の柱
  binPlateR: 85, binPlateT: 5,
  bin: { rBottom: 90, rTop: 110, h: 235, taperDeg: 4.9 }, // 参
  lipo: { l: 77.8, w: 32.5, h: 23.2 }, // 参
  tray: { wall: 2.5, floor: 2.5, gap: 0.75, y0: -42 }, // 仮 電池の受け（中心側の端の Y）
  sw1: { r: 118, deg: 245 }, // 仮 SW1 の位置（中心からの距離と向き）
  posts: [[58, 46], [-58, 46]], // 仮 上の2本。下の2本は輪0・輪1の向き（下で足す）
  postR2: 74, // 仮 下の2本の、中心からの距離
  stopsDeg: [0, 90, 180, 270], // 仮 ゴミ箱の止め
};
// 輪の向き（上から見て X 右・Y 上。基板の USB が +Y）
// 線の道のりがいちばん短くなる割り当て（下の「線の道のり」）。上から見て反時計回りに 0 → 1 → 2
const WHEELS = [[0, 330], [1, 90], [2, 210]];
const wheelAt = (deg) => WHEELS.find(([, d]) => d === deg)[0];

const Z = {};
Z.cp0 = V.mountZ + V.podT; // 中央板の下面
Z.cp1 = Z.cp0 + V.cpT; // 中央板の上面
Z.board0 = Z.cp1 + V.board.spacer;
Z.board1 = Z.board0 + V.board.t;
Z.comp1 = Z.board1 + V.board.tallest;
Z.air1 = Z.comp1 + V.board.air;
Z.plate0 = Z.cp1 + V.standoff;
Z.plate1 = Z.plate0 + V.binPlateT;
Z.binTop = Z.plate1 + V.bin.h;
const wheelC = V.wheelD / 2;

// ---------------------------------------------------------------------------
// 形（上から見た凸多角形 × 高さの範囲）
// ---------------------------------------------------------------------------
const rad = (d) => (d * Math.PI) / 180;
const axes = (deg) => {
  const a = rad(deg);
  return { u: [Math.cos(a), Math.sin(a)], t: [-Math.sin(a), Math.cos(a)] };
};
const at = (deg, a, p) => {
  const { u, t } = axes(deg);
  return [a * u[0] + p * t[0], a * u[1] + p * t[1]];
};
const lrect = (deg, a0, a1, p0, p1) => [at(deg, a0, p0), at(deg, a1, p0), at(deg, a1, p1), at(deg, a0, p1)];
const rect = (x0, y0, x1, y1) => [[x0, y0], [x1, y0], [x1, y1], [x0, y1]];
const circ = (cx, cy, r, n = 32) => Array.from({ length: n }, (_, i) => [cx + r * Math.cos((2 * Math.PI * i) / n), cy + r * Math.sin((2 * Math.PI * i) / n)]);
function clip(poly, n, c) { // n·p ≤ c の側を残す
  const out = [];
  for (let i = 0; i < poly.length; i++) {
    const p = poly[i], q = poly[(i + 1) % poly.length];
    const dp = n[0] * p[0] + n[1] * p[1] - c, dq = n[0] * q[0] + n[1] * q[1] - c;
    if (dp <= 0) out.push(p);
    if (dp * dq < 0) { const s = dp / (dp - dq); out.push([p[0] + s * (q[0] - p[0]), p[1] + s * (q[1] - p[1])]); }
  }
  return out;
}
const bbox = (pts) => {
  const xs = pts.map((p) => p[0]), ys = pts.map((p) => p[1]);
  return { x0: Math.min(...xs), x1: Math.max(...xs), y0: Math.min(...ys), y1: Math.max(...ys) };
};
const area = (poly) => Math.abs(poly.reduce((s, p, i) => { const q = poly[(i + 1) % poly.length]; return s + p[0] * q[1] - q[0] * p[1]; }, 0)) / 2;

// 凸多角形どうしの距離（重なれば 0）
function polyDist(A, B) {
  const sep = (P, Q) => {
    for (let i = 0; i < P.length; i++) {
      const p = P[i], q = P[(i + 1) % P.length];
      const n = [q[1] - p[1], p[0] - q[0]];
      const pr = (X) => X.map((v) => n[0] * v[0] + n[1] * v[1]);
      const a = pr(P), b = pr(Q);
      if (Math.max(...a) < Math.min(...b) || Math.max(...b) < Math.min(...a)) return true;
    }
    return false;
  };
  if (!sep(A, B) && !sep(B, A)) return 0;
  const ps = (p, a, b) => {
    const d = [b[0] - a[0], b[1] - a[1]], L = d[0] * d[0] + d[1] * d[1];
    let s = L ? ((p[0] - a[0]) * d[0] + (p[1] - a[1]) * d[1]) / L : 0;
    s = Math.max(0, Math.min(1, s));
    return Math.hypot(p[0] - a[0] - s * d[0], p[1] - a[1] - s * d[1]);
  };
  let m = Infinity;
  for (const [P, Q] of [[A, B], [B, A]]) for (const p of P) for (let i = 0; i < Q.length; i++) m = Math.min(m, ps(p, Q[i], Q[(i + 1) % Q.length]));
  return m;
}

const O = []; // {id, g, poly, z:[z0,z1], cls, label}
const add = (o) => (O.push(o), o);

// 駆動ユニット（モータ・ブラケット・ハブ・ホイール）とモータ台
const holes = {}; // 輪ごとのブラケットの穴（内側・外側の列）
for (const [i, d] of WHEELS) {
  const R = V.R, face = R - V.faceToWheel;
  add({ id: `wheel${i}`, g: `drive${i}`, cls: 'wheel', poly: lrect(d, R - V.wheelW / 2, R + V.wheelW / 2, -wheelC, wheelC), z: [0, V.wheelD] });
  add({ id: `hub${i}`, g: `drive${i}`, cls: 'motor', poly: lrect(d, face, R - V.wheelW / 2, -V.hubR, V.hubR), z: [wheelC - V.hubR, wheelC + V.hubR] });
  add({ id: `motor${i}`, g: `drive${i}`, cls: 'motor', poly: lrect(d, R - V.wheelToRear, face, -V.motorR, V.motorR), z: V.motorZ });
  add({ id: `flange${i}`, g: `drive${i}`, cls: 'bracket', poly: lrect(d, face - V.flangeLen, face, -V.flangeW / 2, V.flangeW / 2), z: [V.mountZ - V.flangeT, V.mountZ] });
  add({ id: `plate${i}`, g: `drive${i}`, cls: 'bracket', poly: lrect(d, face - V.plateT, face, -V.flangeW / 2, V.flangeW / 2), z: [V.bracketLowZ, V.mountZ] });
  add({ id: `pod${i}`, g: `pod${i}`, cls: 'pod', part: 'pod', poly: lrect(d, V.podA[0], V.podA[1], -V.podP, V.podP), z: [V.mountZ, Z.cp0] });
  const ao = R - V.outerRow, ai = ao - V.holeAx, h = V.holeTan / 2;
  holes[i] = { outer: [at(d, ao, -h), at(d, ao, h)], inner: [at(d, ai, -h), at(d, ai, h)], extra: [at(d, 57, -24), at(d, 57, 24)] };
  // ねじの頭（座金 Ø7）。外側の列はモータ台の上、内側の列と継ぎのねじは中央板の上
  holes[i].outer.forEach((p, k) => add({ id: `boltO${i}${k}`, g: `pod${i}`, cls: 'bolt', poly: circ(...p, 3.5, 12), z: [Z.cp0, Z.cp0 + 3] }));
  [...holes[i].inner, ...holes[i].extra].forEach((p, k) => add({ id: `boltI${i}${k}`, g: 'cp', cls: 'bolt', poly: circ(...p, 3.5, 12), z: [Z.cp1, Z.cp1 + 3] }));
}

// 中央板: 造形範囲の四角を、各輪の向きの縁で切る
let cp = rect(-V.bed / 2, -V.bed / 2, V.bed / 2, V.bed / 2);
for (const [, d] of WHEELS) cp = clip(cp, axes(d).u, V.cpFlat);
add({ id: 'cp', g: 'cp', cls: 'cp', part: 'cp', poly: cp, z: [Z.cp0, Z.cp1] });

// 線を通す穴（左: モータの線、右: エンコーダの線）
const wireHoles = [[-54, 14], [54, 14]];
wireHoles.forEach(([x, y], k) => add({ id: `hole${k}`, g: 'cp', cls: 'hole', poly: circ(x, y, 8, 20), z: [Z.cp0, Z.cp1] }));

// 基板（長い辺を Y に。01 の「上の辺」= モータの口 が −X、USB が +Y）
const B = V.board;
add({ id: 'board', g: 'board', cls: 'board', poly: rect(-B.w / 2, -B.h / 2, B.w / 2, B.h / 2), z: [Z.board0, Z.board1] });
add({ id: 'boardParts', g: 'board', cls: 'keep', poly: rect(-B.w / 2, -B.h / 2, B.w / 2, B.h / 2), z: [Z.board1, Z.comp1] });
add({ id: 'boardAir', g: 'board', cls: 'keep', poly: rect(-B.w / 2, -B.h / 2, B.w / 2, B.h / 2), z: [Z.comp1, Z.air1] });
const spacerXY = [[1, 1], [-1, 1], [1, -1], [-1, -1]].map(([sx, sy]) => [sx * (B.w / 2 - B.holeIn), sy * (B.h / 2 - B.holeIn)]);
spacerXY.forEach((p, k) => add({ id: `spacer${k}`, g: 'board', cls: 'spacer', poly: circ(...p, 3.2, 12), z: [Z.cp1, Z.board0] }));

// 基板の口（01 の wires.md の穴の位置を、この向きに回した点）。図の目印だけ
const P254 = 2.54, MX = (150 - 47 * P254) / 2, MY = (90 - 29 * P254) / 2;
const hole01 = (c, r) => { const bx = -75 + MX + (c - 1) * P254, by = 45 - MY - (r - 1) * P254; return [-by, bx]; };
const marks = [
  ['J2 輪0', hole01(21, 3), 'm'], ['J5 輪1', hole01(31, 3), 'm'], ['J7 輪2', hole01(41, 3), 'm'],
  ['J3 輪0', hole01(5, 29), 'e'], ['J6 輪1', hole01(13, 29), 'e'], ['J8 輪2', hole01(21, 29), 'e'],
  ['J9 電源', hole01(2, 11), 'p'], ['J10 LED', hole01(2, 18), 'p'],
  ['USB', [hole01(38, 23)[0], hole01(48, 23)[1] + 5], 'u'], ['JP1', hole01(46, 30), 'u'], ['アンテナ', [hole01(38, 23)[0], hole01(29, 23)[1] - 4], 'a'],
];

// ゴミ箱の板と柱
const postXY = [...V.posts, at(210, V.postR2, 0), at(330, V.postR2, 0)];
postXY.forEach((p, k) => add({ id: `post${k}`, g: 'post', cls: 'post', poly: circ(...p, 3.2, 12), z: [Z.cp1, Z.plate0] }));
add({ id: 'binPlate', g: 'binPlate', cls: 'binplate', part: 'binPlate', poly: circ(0, 0, V.binPlateR, 48), z: [Z.plate0, Z.plate1] });
for (const d of V.stopsDeg) {
  add({ id: `stopFoot${d}`, g: `stop${d}`, cls: 'stop', part: d === 0 ? 'stop' : undefined, poly: lrect(d, 77, 95, -12, 12), z: [Z.plate0 - 5, Z.plate0] });
  add({ id: `stopWall${d}`, g: `stop${d}`, cls: 'stop', poly: lrect(d, 91, 95, -12, 12), z: [Z.plate0, Z.plate1 + 20] });
}

// 電池の受け（中央板の下、−Y。外へ引き出す）と、その横に SW1 の腕
const L = V.lipo, T = V.tray;
const trIn = { x: L.w / 2 + T.gap, y0: T.y0 - T.wall, y1: T.y0 - T.wall - T.gap * 2 - L.l };
const lipoZ = [Z.cp0 - 1 - L.h, Z.cp0 - 1];
add({ id: 'lipo', g: 'tray', cls: 'lipo', poly: rect(-L.w / 2, trIn.y0 - T.gap - L.l, L.w / 2, trIn.y0 - T.gap), z: lipoZ });
const trayPoly = rect(-trIn.x - T.wall, trIn.y1, trIn.x + T.wall, T.y0);
add({ id: 'tray', g: 'tray', cls: 'tray', part: 'tray', poly: trayPoly, z: [lipoZ[0] - T.floor, Z.cp0] });
const sw = at(V.sw1.deg, V.sw1.r, 0);
const armPoly = [[-trIn.x - T.wall, -96], [sw[0] - 14, sw[1] + 16], [sw[0] - 14, sw[1] - 16], [-trIn.x - T.wall, -118]];
add({ id: 'arm', g: 'tray', cls: 'tray', poly: armPoly, z: [Z.cp0 - 6, Z.cp0] });
add({ id: 'sw1Top', g: 'sw1', cls: 'sw1', poly: lrect(V.sw1.deg, V.sw1.r - 12, V.sw1.r + 12, -25, 25), z: [Z.cp0, Z.cp0 + 34] }); // カバーの長い向きを接線に
add({ id: 'sw1Body', g: 'sw1', cls: 'sw1', poly: lrect(V.sw1.deg, V.sw1.r - 10, V.sw1.r + 10, -14, 14), z: [Z.cp0 - 6 - 30, Z.cp0 - 6] });
const trayBolts = [[-26, -50], [26, -50], [-26, -80], [26, -80]];
trayBolts.forEach((p, k) => add({ id: `boltT${k}`, g: 'cp', cls: 'bolt', poly: circ(...p, 3.5, 12), z: [Z.cp1, Z.cp1 + 3] }));

// ---------------------------------------------------------------------------
// 検査
// ---------------------------------------------------------------------------
const errs = [], notes = [];
// 1. 造形範囲
const printParts = {
  cp: [cp], pod: [O.find((o) => o.id === 'pod0').poly], binPlate: [circ(0, 0, V.binPlateR, 48)],
  tray: [trayPoly, armPoly], stop: [lrect(0, 77, 95, -12, 12)],
};
for (const [name, polys] of Object.entries(printParts)) {
  const b = bbox(polys.flat()), w = b.x1 - b.x0, h = b.y1 - b.y0;
  const s = `${name}: ${w.toFixed(1)} × ${h.toFixed(1)}mm`;
  if (Math.max(w, h) > V.bed) errs.push(`造形範囲を超える ${s}`); else notes.push(`造形範囲 OK ${s}`);
}
// 2. すきま（触れてよい組み合わせを除く）
const ok = new Set([
  'cp|pod0', 'cp|pod1', 'cp|pod2', 'drive0|pod0', 'drive1|pod1', 'drive2|pod2', 'board|cp', 'cp|post', 'binPlate|post',
  'binPlate|stop0', 'binPlate|stop90', 'binPlate|stop180', 'binPlate|stop270', 'cp|tray', 'sw1|tray',
].map((s) => s.split('|').sort().join('|')));
const zgap = (a, b) => Math.max(0, Math.max(a[0], b[0]) - Math.min(a[1], b[1]));
const solid = O.filter((o) => o.cls !== 'hole');
const pairs = [];
for (let i = 0; i < solid.length; i++) for (let j = i + 1; j < solid.length; j++) {
  const a = solid[i], b = solid[j];
  if (a.g === b.g || ok.has([a.g, b.g].sort().join('|'))) continue;
  if (a.cls === 'keep' && b.cls === 'keep') continue;
  const need = a.cls === 'wheel' || b.cls === 'wheel' ? 3 : a.cls === 'keep' || b.cls === 'keep' ? 0.01 : 2;
  const dz = zgap(a.z, b.z);
  if (dz > need) continue;
  const d = Math.hypot(polyDist(a.poly, b.poly), dz);
  pairs.push({ a: a.id, b: b.id, d, need });
}
pairs.sort((p, q) => p.d - q.d);
for (const p of pairs) if (p.d < p.need) errs.push(`すきま不足 ${p.a} − ${p.b}: ${p.d.toFixed(1)}mm（${p.need}mm 以上）`);
const close = pairs.filter((p) => p.d >= p.need).slice(0, 8).map((p) => `${p.a} − ${p.b} ${p.d.toFixed(1)}mm`);
notes.push(`いちばん近い組み合わせ: ${close.join('、')}`);
// 線の穴がモータ台・中央板の縁にかからないか
for (const h of O.filter((o) => o.cls === 'hole')) {
  for (const [i] of WHEELS) { const d = polyDist(h.poly, O.find((o) => o.id === `pod${i}`).poly); if (d < 2) errs.push(`${h.id} がモータ台${i} に近い（${d.toFixed(1)}mm）`); }
}
// 基板・柱・電池の受けのねじが中央板の上にあるか（縁から 5mm 以上）
const inside = (p, poly, m) => poly.every((a, i) => { const b = poly[(i + 1) % poly.length]; const n = [b[1] - a[1], a[0] - b[0]]; const L = Math.hypot(...n); return (n[0] * (p[0] - a[0]) + n[1] * (p[1] - a[1])) / L <= -m; });
for (const [name, pts] of [['基板のスペーサ', spacerXY], ['柱', postXY], ['電池の受けのねじ', trayBolts], ['内側の列のねじ', WHEELS.flatMap(([i]) => holes[i].inner)], ['継ぎのねじ', WHEELS.flatMap(([i]) => holes[i].extra)]]) {
  for (const p of pts) if (!inside(p, cp, 5)) errs.push(`${name} (${p.map((v) => v.toFixed(1)).join(', ')}) が中央板の縁から 5mm 未満`);
}
// 外側の列のねじは中央板の外（モータ台だけ）
for (const [i] of WHEELS) for (const p of holes[i].outer) if (inside(p, cp, -4)) errs.push(`輪${i} の外側の列のねじが中央板の下に入る`);
// 柱がゴミ箱の板の縁から 6mm 以上内側か
for (const p of postXY) if (Math.hypot(...p) > V.binPlateR - 6) errs.push(`柱 (${p.join(', ')}) がゴミ箱の板の縁に近い`);
// ゴミ箱と止めのすきま（止めの内側の面をゴミ箱のテーパーに合わせて傾ける前提）
const binR = (z) => V.bin.rBottom + (z - Z.plate1) * Math.tan(rad(V.bin.taperDeg));
notes.push(`止めの内側の面: 板の上面で r=91（ゴミ箱 r=${binR(Z.plate1).toFixed(1)}）、20mm 上で r=${(91 + 20 * Math.tan(rad(V.bin.taperDeg))).toFixed(1)}（ゴミ箱 r=${binR(Z.plate1 + 20).toFixed(1)}）`);
// SW1 がゴミ箱の上の縁より外か
const swR = Math.hypot(...sw);
notes.push(`SW1 の中心: (${sw.map((v) => v.toFixed(0)).join(', ')})、中心から ${swR.toFixed(0)}mm（ゴミ箱の上の縁は ${V.bin.rTop}mm）`);
if (swR < V.bin.rTop + 5) errs.push('SW1 がゴミ箱の上の縁の下に入る');
// 地上高
const ground = Math.min(...O.filter((o) => o.cls !== 'wheel').map((o) => o.z[0]));
const groundBy = O.filter((o) => o.cls !== 'wheel' && o.z[0] === ground).map((o) => o.id);
notes.push(`いちばん低い所: ${ground.toFixed(1)}mm（${groundBy.join('・')}。仮の値）。ベースの造形物でいちばん低いのは電池の受け ${Math.min(...O.filter((o) => o.g === 'tray').map((o) => o.z[0])).toFixed(1)}mm`);
// 基板の部品とゴミ箱の板のすきま
notes.push(`高さ: 取付面 ${V.mountZ}、中央板 ${Z.cp0}〜${Z.cp1}、基板 ${Z.board0}〜${Z.board1}、部品 〜${Z.comp1.toFixed(1)}、空ける所 〜${Z.air1.toFixed(1)}、ゴミ箱の板 ${Z.plate0}〜${Z.plate1}、ゴミ箱の上の縁 ${Z.binTop}`);
if (Z.air1 > Z.plate0) errs.push('基板の上の空きがゴミ箱の板に届く');

// 線の道のり: モータの後ろ → 中央板の下 → 穴 → 基板の口（上がる分として 45mm を足す）
const dist = (p, q) => Math.hypot(p[0] - q[0], p[1] - q[1]);
const term = Object.fromEntries(marks.map(([n, p]) => [n.split(' ')[0], p]));
const wireLen = WHEELS.map(([i, d]) => {
  const rear = at(d, V.R - V.wheelToRear, 0);
  const jm = term[['J2', 'J5', 'J7'][i]], je = term[['J3', 'J6', 'J8'][i]];
  return { i, motor: dist(rear, wireHoles[0]) + dist(wireHoles[0], jm) + 45, enc: dist(rear, wireHoles[1]) + dist(wireHoles[1], je) + 45 };
});
notes.push('線の道のり（目安）: ' + wireLen.map((w) => `輪${w.i} モータ ${w.motor.toFixed(0)}mm・エンコーダ ${w.enc.toFixed(0)}mm`).join('、'));

// 3. 重心（重さは仮の値が多い。plan.md の表）
const cen = (poly) => { const b = bbox(poly); return [(b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2]; };
const mass = [];
const m = (name, g, xy, z, src) => mass.push({ name, g, x: xy[0], y: xy[1], z, src });
for (const [i, d] of WHEELS) {
  m(`モータ${i}`, 175, at(d, V.R - (V.wheelToRear + V.faceToWheel) / 2, 0), (V.motorZ[0] + V.motorZ[1]) / 2, '仮');
  m(`ブラケット${i}`, 25, at(d, V.R - V.faceToWheel - 15, 0), 50, '仮');
  m(`ハブ${i}`, 12, at(d, V.R - 13.7, 0), wheelC, '仕');
  m(`ホイール${i}`, 80, at(d, V.R, 0), wheelC, '仕（相当品は未計量）');
  m(`モータ台${i}`, area(O.find((o) => o.id === `pod${i}`).poly) * V.podT * 1.27e-3 * 0.7, cen(O.find((o) => o.id === `pod${i}`).poly), V.mountZ + V.podT / 2, '体積から');
}
m('中央板', area(cp) * V.cpT * 1.27e-3 * 0.55, [0, 0], (Z.cp0 + Z.cp1) / 2, '体積から');
m('ゴミ箱の板', Math.PI * V.binPlateR ** 2 * V.binPlateT * 1.27e-3 * 0.5, [0, 0], (Z.plate0 + Z.plate1) / 2, '体積から');
m('止め×4', 32, [0, 0], Z.plate1, '仮');
m('柱×4', 20, [0, 0], (Z.cp1 + Z.plate0) / 2, '仮');
m('電池の受けと SW1 の腕', 35, cen(trayPoly), Z.cp0 - 14, '仮');
m('基板（部品つき）', 130, [0, 0], Z.board1 + 8, '仮');
m('LiPo', 121, cen(O.find((o) => o.id === 'lipo').poly), (lipoZ[0] + lipoZ[1]) / 2, '参');
m('SW1・F1・XT60・14AWG', 70, [sw[0] + 20, sw[1] + 10], Z.cp0, '仮');
m('ねじ・線', 80, [0, 0], Z.cp0, '仮');
m('ゴミ箱', 228, [0, 0], Z.plate1 + V.bin.h * 0.47, '参（量り直す）');
const cog = (extra = []) => {
  const all = [...mass, ...extra], M = all.reduce((s, e) => s + e.g, 0);
  return { M, x: all.reduce((s, e) => s + e.g * e.x, 0) / M, y: all.reduce((s, e) => s + e.g * e.y, 0) / M, z: all.reduce((s, e) => s + e.g * e.z, 0) / M };
};
const contacts = WHEELS.map(([, d]) => at(d, V.R, 0));
const tip = (c) => {
  let worst = Infinity;
  for (let i = 0; i < 3; i++) {
    const a = contacts[i], b = contacts[(i + 1) % 3];
    const n = [b[1] - a[1], a[0] - b[0]], L = Math.hypot(...n);
    worst = Math.min(worst, Math.abs(n[0] * (c.x - a[0]) + n[1] * (c.y - a[1])) / L);
  }
  return { edge: worst, g: worst / c.z };
};
const c0 = cog(), c1 = cog([{ name: '空き缶（中身入り）', g: 350, x: 0, y: 0, z: Z.plate1 + 35 }]);
const t0 = tip(c0), t1 = tip(c1);
notes.push(`重心（空）: 全体 ${c0.M.toFixed(0)}g、(${c0.x.toFixed(1)}, ${c0.y.toFixed(1)})、高さ ${c0.z.toFixed(0)}mm。倒れる縁まで ${t0.edge.toFixed(1)}mm → 横に ${t0.g.toFixed(2)}g の加速度で倒れ始める`);
notes.push(`重心（350g の缶入り）: 全体 ${c1.M.toFixed(0)}g、(${c1.x.toFixed(1)}, ${c1.y.toFixed(1)})、高さ ${c1.z.toFixed(0)}mm → ${t1.g.toFixed(2)}g`);

// ---------------------------------------------------------------------------
// 図
// ---------------------------------------------------------------------------
const FONT = "font-family=\"'Yu Gothic','Meiryo',sans-serif\"";
const f1 = (v) => (Math.round(v * 10) / 10).toString();
const STY = {
  wheel: 'fill="#4a4a4a" fill-opacity="0.85" stroke="#222"',
  motor: 'fill="#9a9a9a" fill-opacity="0.35" stroke="#555" stroke-dasharray="3 2"',
  bracket: 'fill="#b8c4d6" fill-opacity="0.6" stroke="#5a6b85" stroke-dasharray="3 2"',
  pod: 'fill="#e8923a" fill-opacity="0.75" stroke="#8a4a10"',
  cp: 'fill="#f4c46a" fill-opacity="0.55" stroke="#8a6410" stroke-width="1.5"',
  hole: 'fill="#ffffff" stroke="#8a6410"',
  board: 'fill="#3d9a6a" fill-opacity="0.45" stroke="#1d5a3a"',
  spacer: 'fill="#333"',
  post: 'fill="#666" stroke="#222"',
  binplate: 'fill="none" stroke="#8040b0" stroke-width="1.5" stroke-dasharray="8 4"',
  stop: 'fill="#a070d0" fill-opacity="0.8" stroke="#5a2a80"',
  lipo: 'fill="#4a7fb5" fill-opacity="0.35" stroke="#2a4f85" stroke-dasharray="3 2"',
  tray: 'fill="#d97a6a" fill-opacity="0.45" stroke="#8a3a2a" stroke-dasharray="3 2"',
  sw1: 'fill="#e03030" fill-opacity="0.8" stroke="#801010"',
  bolt: 'fill="#ffffff" stroke="#111" stroke-width="1.2"',
};
const pathOf = (poly, sx, sy) => 'M' + poly.map((p) => `${f1(sx(p[0]))},${f1(sy(p[1]))}`).join('L') + 'Z';
const txt = (x, y, s, size = 11, extra = '') => `<text x="${f1(x)}" y="${f1(y)}" font-size="${size}" ${FONT} ${extra}>${s}</text>`;

function topSvg() {
  const S = 2.3, W = 780, H = 1000, cx = 390, cy = 470;
  const sx = (x) => cx + x * S, sy = (y) => cy - y * S;
  const out = [`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">`, `<rect width="${W}" height="${H}" fill="#ffffff"/>`];
  out.push(txt(20, 28, '駆動ベースの概略（上から見た図）', 18, 'font-weight="bold"'));
  out.push(txt(20, 48, '参考値と仮の値で描いた計画用の図。寸法は採寸（measure.md）のあとで決め直す。破線は中央板の下にある物。', 11, 'fill="#444"'));
  const order = ['motor', 'bracket', 'lipo', 'tray', 'wheel', 'pod', 'cp', 'hole', 'sw1', 'board', 'spacer', 'bolt', 'post', 'stop'];
  for (const cls of order) for (const o of O.filter((q) => q.cls === cls)) out.push(cls === 'bolt' ? (() => { const b = bbox(o.poly); return `<circle cx="${f1(sx((b.x0 + b.x1) / 2))}" cy="${f1(sy((b.y0 + b.y1) / 2))}" r="${2.75 * S}" ${STY.bolt}/>`; })() : `<path d="${pathOf(o.poly, sx, sy)}" ${STY[cls]}/>`);
  // ゴミ箱の板と、ゴミ箱の底・上の縁
  out.push(`<circle cx="${cx}" cy="${cy}" r="${V.binPlateR * S}" ${STY.binplate}/>`);
  out.push(`<circle cx="${cx}" cy="${cy}" r="${V.bin.rBottom * S}" fill="none" stroke="#8040b0" stroke-opacity="0.5" stroke-dasharray="2 3"/>`);
  out.push(`<circle cx="${cx}" cy="${cy}" r="${V.bin.rTop * S}" fill="none" stroke="#8040b0" stroke-opacity="0.5" stroke-dasharray="2 3"/>`);
  // 口の目印
  const mc = { m: '#c03020', e: '#2050c0', p: '#c03020', u: '#106030', a: '#106030' };
  for (const [name, p, k] of marks) {
    out.push(`<circle cx="${f1(sx(p[0]))}" cy="${f1(sy(p[1]))}" r="3" fill="${mc[k]}"/>`);
    const dx = 6, anchor = 'start';
    out.push(txt(sx(p[0]) + dx, sy(p[1]) + 4, name, 9, `fill="${mc[k]}" text-anchor="${anchor}"`));
  }
  // 名前
  const lab = (x, y, s, size = 11, color = '#222') => out.push(txt(sx(x), sy(y), s, size, `fill="${color}" text-anchor="middle"`));
  for (const [i, d] of WHEELS) { const p = at(d, V.R + 22, 0); lab(p[0], p[1] - 2, `輪${i}`, 13); const q = at(d, 92, d === 90 ? 50 : -50); lab(q[0], q[1], `モータ台${i}`, 9, '#8a4a10'); }
  lab(0, 30, '基板 150×90', 12, '#1d5a3a');
  lab(0, 20, '（部品面が上）', 9, '#1d5a3a');
  lab(-72, 70, '中央板', 11, '#8a6410');
  lab(0, -100, 'LiPo（下）', 10, '#2a4f85');
  { const q = at(V.sw1.deg, V.sw1.r + 26, 0); lab(q[0], q[1] - 4, 'SW1（F1 も腕に）', 10, '#801010'); }
  lab(-54, 26, '線の穴', 9, '#8a6410'); lab(54, 26, '線の穴', 9, '#8a6410');
  { const q = at(52, V.bin.rTop + 4, 0); lab(q[0] + 10, q[1], 'ゴミ箱の上の縁 Ø220', 9, '#8040b0'); }
  lab(postXY[0][0] + 9, postXY[0][1] + 5, '柱', 9, '#444');
  // 方位
  out.push(`<line x1="${W - 90}" y1="${H - 140}" x2="${W - 90}" y2="${H - 190}" stroke="#222" marker-end="url(#ar)"/>`);
  out.push(`<line x1="${W - 90}" y1="${H - 140}" x2="${W - 40}" y2="${H - 140}" stroke="#222" marker-end="url(#ar)"/>`);
  out.push(txt(W - 96, H - 196, 'Y', 11), txt(W - 36, H - 136, 'X', 11));
  out.splice(1, 0, '<defs><marker id="ar" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto"><path d="M0,0L10,5L0,10z" fill="#222"/></marker></defs>');
  // 物差し
  out.push(`<line x1="40" y1="${H - 60}" x2="${40 + 50 * S}" y2="${H - 60}" stroke="#222" stroke-width="2"/>`, txt(40, H - 66, '50mm', 10));
  // 凡例
  const leg = [['wheel', 'ホイール'], ['pod', 'モータ台（×3）'], ['cp', '中央板'], ['board', '基板'], ['stop', 'ゴミ箱の止め（×4）'], ['post', '柱（金属のスペーサ ×4）'], ['tray', '電池の受け＋SW1 の腕（下）'], ['motor', 'モータ（下）'], ['bracket', 'ブラケット（下）'], ['bolt', 'ねじの頭']];
  leg.forEach(([c, s], k) => { const y = H - 175 + (k % 5) * 20, x = 200 + Math.floor(k / 5) * 200; out.push(`<rect x="${x}" y="${y - 10}" width="16" height="12" ${STY[c]}/>`, txt(x + 22, y, s, 10)); });
  out.push('</svg>');
  return out.filter(Boolean).join('\n');
}

function sideSvg() { // 前（−Y）から見た図。横 X、縦 Z
  const S = 2.0, W = 760, H = 900, cx = 360, base = 830;
  const sx = (x) => cx + x * S, sz = (z) => base - z * S;
  const out = [`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">`, `<rect width="${W}" height="${H}" fill="#ffffff"/>`];
  out.push(txt(20, 28, '駆動ベースの概略（前 = −Y の側から見た図）', 18, 'font-weight="bold"'));
  out.push(txt(20, 48, `高さの積み重ね。参考値と仮の値で描いた。輪${wheelAt(90)} は奥（+Y）にあり、軸が手前を向くので丸く見える。`, 11, 'fill="#444"'));
  // ゴミ箱
  const bz0 = Z.plate1, bz1 = Z.binTop;
  out.push(`<path d="M${sx(-V.bin.rBottom)},${sz(bz0)}L${sx(V.bin.rBottom)},${sz(bz0)}L${sx(V.bin.rTop)},${sz(bz1)}L${sx(-V.bin.rTop)},${sz(bz1)}Z" fill="#c9b3e0" fill-opacity="0.35" stroke="#8040b0"/>`);
  out.push(txt(sx(0), sz((bz0 + bz1) / 2), 'ゴミ箱（山田化学 No.335）', 13, 'text-anchor="middle" fill="#5a2a80"'));
  // 物（Y の大きい順＝奥から）
  const items = O.filter((o) => o.cls !== 'hole' && o.cls !== 'keep').map((o) => ({ o, b: bbox(o.poly) })).sort((p, q) => q.b.y1 - p.b.y1);
  for (const { o, b } of items) {
    if (o.id === `wheel${wheelAt(90)}`) { out.push(`<circle cx="${sx(0)}" cy="${sz(wheelC)}" r="${wheelC * S}" ${STY.wheel}/>`); continue; }
    if (o.cls === 'binplate') { out.push(`<rect x="${sx(-V.binPlateR)}" y="${sz(o.z[1])}" width="${2 * V.binPlateR * S}" height="${(o.z[1] - o.z[0]) * S}" fill="#a070d0" fill-opacity="0.6" stroke="#5a2a80"/>`); continue; }
    out.push(`<rect x="${f1(sx(b.x0))}" y="${f1(sz(o.z[1]))}" width="${f1((b.x1 - b.x0) * S)}" height="${f1((o.z[1] - o.z[0]) * S)}" ${STY[o.cls].replace('stroke-dasharray="3 2"', '')}/>`);
  }
  // 基板の上の空き
  out.push(`<rect x="${sx(-V.board.w / 2)}" y="${sz(Z.air1)}" width="${V.board.w * S}" height="${(Z.air1 - Z.board1) * S}" fill="none" stroke="#1d5a3a" stroke-dasharray="4 3"/>`);
  out.push(txt(sx(0), sz(Z.comp1) + 14, '基板の部品（最大 27mm と仮定）', 9, 'text-anchor="middle" fill="#1d5a3a"'));
  // 床
  out.push(`<line x1="20" y1="${sz(0)}" x2="${W - 20}" y2="${sz(0)}" stroke="#222" stroke-width="2"/>`, txt(24, sz(0) + 16, '床', 11));
  // 高さの目盛り
  const ticks = [[0, '床 0'], [V.mountZ, `取付面 ${V.mountZ}`], [Z.cp1, `中央板の上 ${Z.cp1}`], [Z.board0, `基板 ${Z.board0}`], [Z.air1, `基板の上の空き 〜${f1(Z.air1)}`], [Z.plate0, `ゴミ箱の板 ${Z.plate0}〜${Z.plate1}`], [Z.binTop, `ゴミ箱の上の縁 ${Z.binTop}`], [V.wheelD, `ホイールの上 ${V.wheelD}`], [ground, `いちばん低い所 ${ground}（仮）`]];
  let lastY = -Infinity;
  for (const [z, s] of ticks.sort((p, q) => q[0] - p[0])) { const y = Math.max(sz(z) + 4, lastY + 12); lastY = y; out.push(`<line x1="${W - 150}" y1="${sz(z)}" x2="${W - 140}" y2="${sz(z)}" stroke="#444"/>`, `<line x1="${W - 140}" y1="${sz(z)}" x2="${W - 137}" y2="${y - 4}" stroke="#999"/>`, txt(W - 136, y, s, 10)); }
  out.push(`<line x1="${W - 145}" y1="${sz(0)}" x2="${W - 145}" y2="${sz(Z.binTop)}" stroke="#444"/>`);
  // 名前
  out.push(txt(sx(0), sz(Z.cp1) - 4, '中央板', 10, 'text-anchor="middle" fill="#8a6410"'));
  out.push(txt(sx(-V.R), sz(V.wheelD) - 6, `輪${wheelAt(210)}`, 11, 'text-anchor="middle"'), txt(sx(V.R), sz(V.wheelD) - 6, `輪${wheelAt(330)}`, 11, 'text-anchor="middle"'));
  out.push(txt(sx(sw[0]), sz(Z.cp0 + 34) - 4, 'SW1', 10, 'text-anchor="middle" fill="#801010"'));
  out.push(txt(sx(0), sz(lipoZ[0]) + 14, 'LiPo と受け', 9, 'text-anchor="middle" fill="#2a4f85"'));
  out.push(`<line x1="40" y1="${H - 30}" x2="${40 + 50 * S}" y2="${H - 30}" stroke="#222" stroke-width="2"/>`, txt(40, H - 36, '50mm', 10));
  out.push('</svg>');
  return out.join('\n');
}

// 採寸の図（横から）。上: 姿勢1（取付面を下にして机に置く）で A・B。下: 姿勢2（ホイールを机に置く）で C・D。参考値で描いた形
function measureSideSvg() {
  const S = 3.6, W = 820, H = 810, ox = 170;
  const R = V.R, face = R - V.faceToWheel, a0 = R - V.wheelToRear, ai = R - V.outerRow - V.holeAx;
  const sx = (a) => ox + (a - a0) * S;
  const out = [`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">`, `<rect width="${W}" height="${H}" fill="#ffffff"/>`,
    '<defs><marker id="a2" viewBox="0 0 10 10" refX="5" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0,0L10,5L0,10z" fill="#c03020"/></marker></defs>'];
  out.push(txt(20, 28, '採寸の姿勢と測る所（横から見た図）', 18, 'font-weight="bold"'));
  out.push(txt(20, 48, '駆動ユニットを1組組んで測る。形は参考値で描いたもので、実物と違ってよい。', 11, 'fill="#444"'));
  const red = 'stroke="#c03020" stroke-width="1.5" marker-start="url(#a2)" marker-end="url(#a2)"';
  const dash = (x1, y1, x2, y2) => out.push(`<line x1="${f1(x1)}" y1="${f1(y1)}" x2="${f1(x2)}" y2="${f1(y2)}" stroke="#c03020" stroke-dasharray="3 2"/>`);
  // 1 つの姿勢を描く。up(z) は机からの高さ
  const unit = (base, up, label) => {
    const sh = (h) => base - h * S;
    const box = (a1, a2, z1, z2, sty) => { const h1 = Math.min(up(z1), up(z2)), h2 = Math.max(up(z1), up(z2)); out.push(`<rect x="${f1(sx(a1))}" y="${f1(sh(h2))}" width="${f1((a2 - a1) * S)}" height="${f1((h2 - h1) * S)}" ${sty}/>`); };
    out.push(`<rect x="40" y="${base}" width="${W - 80}" height="12" fill="#d8c8a8" stroke="#8a7a58"/>`, txt(44, base + 28, label, 12, 'font-weight="bold"'));
    const gb = face - 22; // ギヤボックスの長さ（絵のための仮の値）
    box(a0, gb, V.motorZ[0] + 1, V.motorZ[1] - 1, 'fill="#c8c8c8" stroke="#555"');
    box(gb, face, V.motorZ[0], V.motorZ[1], 'fill="#d8c890" stroke="#7a6a30"');
    box(face, R - V.wheelW / 2, wheelC - V.hubR, wheelC + V.hubR, 'fill="#999" stroke="#444"');
    box(R - V.wheelW / 2, R + V.wheelW / 2, 0, V.wheelD, 'fill="#4a4a4a" fill-opacity="0.85" stroke="#222"');
    box(face - V.flangeLen, face, V.mountZ - V.flangeT, V.mountZ, 'fill="#8fa3c0" stroke="#3a4b65"');
    box(face - V.plateT, face, V.bracketLowZ, V.mountZ, 'fill="#8fa3c0" stroke="#3a4b65"');
    out.push(txt(sx((a0 + gb) / 2), sh(up((V.motorZ[0] + V.motorZ[1]) / 2)) + 4, 'モータの胴', 11, 'text-anchor="middle"'));
    out.push(txt(sx((gb + face) / 2), sh(up((V.motorZ[0] + V.motorZ[1]) / 2)) - 4, 'ギヤ', 11, 'text-anchor="middle"'), txt(sx((gb + face) / 2), sh(up((V.motorZ[0] + V.motorZ[1]) / 2)) + 10, 'ボックス', 11, 'text-anchor="middle"'));
    out.push(txt(sx(R), sh(up(wheelC)) + 4, 'ホイール', 10, 'text-anchor="middle" fill="#fff"'));
    return sh;
  };
  const vdim = (sh, a, h1, h2, s) => out.push(`<line x1="${f1(sx(a))}" y1="${f1(sh(h1))}" x2="${f1(sx(a))}" y2="${f1(sh(h2))}" ${red}/>`, txt(sx(a) + 6, sh((h1 + h2) / 2) + 4, s, 13, 'fill="#c03020" font-weight="bold"'));
  const hdim = (sh, a1, a2, h, s) => out.push(`<line x1="${f1(sx(a1))}" y1="${f1(sh(h))}" x2="${f1(sx(a2))}" y2="${f1(sh(h))}" ${red}/>`, txt(sx((a1 + a2) / 2), sh(h) - 6, s, 13, 'fill="#c03020" font-weight="bold" text-anchor="middle"'));

  // 姿勢1: 取付面を下に（机からの高さ = 60 − z）
  const up1 = (z) => V.mountZ - z;
  const sh1 = unit(320, up1, '姿勢1: 取付面を下にして机に置く（ホイールが上）');
  out.push(txt(sx(face - V.flangeLen / 2), sh1(0) - 5, '取付面（机に当たる）', 9, 'text-anchor="middle" fill="#3a4b65"'));
  vdim(sh1, R + V.wheelW / 2 + 6, 0, V.mountZ, 'A');
  dash(sx(R - 4), sh1(V.mountZ), sx(R + V.wheelW / 2 + 9), sh1(V.mountZ));
  out.push(`<line x1="${f1(sx(face + 2))}" y1="${f1(sh1(0))}" x2="${f1(sx(face + 2))}" y2="${f1(sh1(up1(wheelC - V.hubR)))}" ${red}/>`, txt(sx(face + 2), sh1(up1(wheelC - V.hubR)) - 8, 'B1', 13, 'fill="#c03020" font-weight="bold" text-anchor="middle"'));
  vdim(sh1, a0 + 8, 0, up1(V.motorZ[0]), 'B2');
  dash(sx(a0 + 4), sh1(up1(V.motorZ[0])), sx(a0 + 40), sh1(up1(V.motorZ[0])));
  out.push(txt(sx(a0) - 6, sh1(30), 'B2 はモータの胴・', 9, 'text-anchor="end"'), txt(sx(a0) - 6, sh1(26), 'ブラケット・ねじの', 9, 'text-anchor="end"'), txt(sx(a0) - 6, sh1(22), 'いちばん高い所', 9, 'text-anchor="end"'));

  // 姿勢2: ふつうの向き（ホイールを机に置き、モータの後ろを台で支える）
  const up2 = (z) => z;
  const sh2 = unit(730, up2, '姿勢2: ふつうの向き（ホイールを机に置き、モータの後ろを台で支えてフランジを水平に）');
  { const face = V.R - V.faceToWheel; out.push(txt(sx(face - V.flangeLen) - 6, sh2(V.mountZ) + 2, 'フランジ →', 10, 'fill="#3a4b65" font-weight="bold" text-anchor="end"'), txt(sx(face - V.flangeLen) - 6, sh2(V.mountZ) + 15, '（ブラケットの平らな板、穴 4 つ）', 9, 'fill="#3a4b65" text-anchor="end"'), txt(sx(face) + 3, sh2(V.mountZ + 3), '← 立ち上がり', 9, 'fill="#3a4b65"')); }
  out.push(`<rect x="${f1(sx(a0 + 4))}" y="${f1(sh2(V.motorZ[0]))}" width="${f1(14 * S)}" height="${f1(V.motorZ[0] * S)}" fill="#e8dcc0" stroke="#8a7a58"/>`, txt(sx(a0 + 11), sh2(V.motorZ[0] / 2) + 4, '台', 9, 'text-anchor="middle"'));
  // 目印のねじ（内側の列に上から差す）と、当てる直角定規
  out.push(`<rect x="${f1(sx(ai) - 1.5 * S)}" y="${f1(sh2(V.mountZ + 14))}" width="${3 * S}" height="${17 * S}" fill="#e0b020" stroke="#806000"/>`);
  out.push(`<rect x="${f1(sx(ai) - 3 * S)}" y="${f1(sh2(V.mountZ + 16))}" width="${6 * S}" height="${2 * S}" fill="#e0b020" stroke="#806000"/>`);
  out.push(txt(sx(ai) - 4, sh2(V.mountZ + 30), '目印のねじ（内側の列の穴に上から差す）', 10, 'text-anchor="end" fill="#806000"'));
  const sq = (a, side) => out.push(`<rect x="${f1(side > 0 ? sx(a) : sx(a) - 1.5 * S)}" y="${f1(sh2(V.mountZ + 26))}" width="${1.5 * S}" height="${(V.mountZ + 26) * S}" fill="#b0b0b0" stroke="#666"/>`);
  sq(R - V.wheelW / 2, -1); sq(R + V.wheelW / 2, 1); sq(a0, -1);
  out.push(txt(sx(R + V.wheelW / 2) + 10, sh2(V.mountZ + 22), '直角定規を立てて当てる', 10, 'fill="#555"'));
  hdim(sh2, ai, R - V.wheelW / 2, V.mountZ + 9, 'C1');
  hdim(sh2, ai, R + V.wheelW / 2, V.mountZ + 18, 'C2');
  hdim(sh2, a0, ai, V.mountZ + 9, 'D');
  out.push(txt(sx(a0) - 6, sh2(30), 'モータの後ろの端', 9, 'text-anchor="end"'), txt(sx(a0) - 6, sh2(26), '（線の出口・曲がりを含む）', 9, 'text-anchor="end"'));

  out.push(txt(40, H - 30, 'A: 机 → ホイールのいちばん高い所　B1: 机 → ハブのいちばん高い所　B2: 机 → ホイール・ハブ以外のいちばん高い所', 10, 'fill="#333"'), txt(40, H - 14, 'C1・C2・D: 目印のねじの中心 → 当てた定規（軸の向きに、横に測る）', 10, 'fill="#333"'));
  out.push('</svg>');
  return out.join('\n');
}

function measureTopSvg() { // ふつうの向き（ホイールが床）で、上からフランジを見た図
  const S = 5, W = 820, H = 470, oy = 230, ox = 110;
  const R = V.R, face = R - V.faceToWheel, aStart = face - V.flangeLen - 8;
  const sx = (a) => ox + (a - aStart) * S, sy = (p) => oy - p * S;
  const out = [`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">`, `<rect width="${W}" height="${H}" fill="#ffffff"/>`,
    '<defs><marker id="a3" viewBox="0 0 10 10" refX="5" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0,0L10,5L0,10z" fill="#c03020"/></marker></defs>'];
  out.push(txt(20, 28, '採寸: フランジと穴（ふつうの向きで上から見た図）', 18, 'font-weight="bold"'));
  out.push(txt(20, 48, 'ホイールを床に置き、取付面を上から見る。ホイールはフランジの下に見える。形は参考値で描いた。', 11, 'fill="#444"'));
  const box = (a1, a2, p1, p2, sty) => out.push(`<rect x="${f1(sx(a1))}" y="${f1(sy(p2))}" width="${f1((a2 - a1) * S)}" height="${f1((p2 - p1) * S)}" ${sty}/>`);
  box(R - V.wheelW / 2, R + V.wheelW / 2, -wheelC, wheelC, 'fill="#4a4a4a" fill-opacity="0.85" stroke="#222"');
  box(face, R - V.wheelW / 2, -V.hubR, V.hubR, 'fill="#999" stroke="#444"');
  box(face - V.flangeLen, face, -V.flangeW / 2, V.flangeW / 2, 'fill="#8fa3c0" fill-opacity="0.9" stroke="#3a4b65"');
  const ao = R - V.outerRow, ai = ao - V.holeAx, h = V.holeTan / 2;
  for (const a of [ai, ao]) for (const p of [-h, h]) out.push(`<circle cx="${sx(a)}" cy="${sy(p)}" r="${1.6 * S}" fill="#fff" stroke="#222"/>`);
  out.push(txt(sx(face - V.flangeLen / 2), sy(V.flangeW / 2) - 8, 'フランジ（取付面）', 11, 'text-anchor="middle" fill="#3a4b65"'));
  out.push(txt(sx(R), sy(wheelC) - 8, 'ホイール', 11, 'text-anchor="middle"'));
  out.push(txt(40, sy(0) + 4, '← モータの後ろ', 10));
  const red = 'stroke="#c03020" stroke-width="1.5" marker-start="url(#a3)" marker-end="url(#a3)"';
  const ln = (x1, y1, x2, y2, s, tx, ty, anchor = 'middle') => out.push(`<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" ${red}/>`, txt(tx, ty, s, 13, `fill="#c03020" font-weight="bold" text-anchor="${anchor}"`));
  ln(sx(ai), sy(-h - 9), sx(ao), sy(-h - 9), 'G1', sx((ai + ao) / 2), sy(-h - 9) + 18);
  ln(sx(ai + 6), sy(-h), sx(ai + 6), sy(h), 'G2', sx(ai + 6) + 8, sy(0) + 4, 'start');
  ln(sx(face - V.flangeLen), sy(V.flangeW / 2 + 9), sx(face), sy(V.flangeW / 2 + 9), 'H1', sx(face - V.flangeLen / 2), sy(V.flangeW / 2 + 9) - 6);
  ln(sx(face - V.flangeLen - 6), sy(-V.flangeW / 2), sx(face - V.flangeLen - 6), sy(V.flangeW / 2), 'H2', sx(face - V.flangeLen - 6) + 5, sy(-6), 'start');
  ln(sx(face - V.flangeLen), sy(h), sx(ai), sy(h), 'H3', sx((face - V.flangeLen + ai) / 2), sy(h) - 6);
  out.push(`<line x1="${sx(ao - 4)}" y1="${sy(wheelC)}" x2="${sx(R)}" y2="${sy(wheelC)}" stroke="#c03020" stroke-dasharray="3 2"/>`, `<line x1="${sx(ao - 4)}" y1="${sy(-wheelC)}" x2="${sx(R)}" y2="${sy(-wheelC)}" stroke="#c03020" stroke-dasharray="3 2"/>`);
  ln(sx(ao), sy(h), sx(ao), sy(wheelC), 'E1', sx(ao) + 8, sy((h + wheelC) / 2) + 4, 'start');
  ln(sx(ao), sy(-h), sx(ao), sy(-wheelC), 'E2', sx(ao) + 8, sy(-(h + wheelC) / 2) + 4, 'start');
  out.push(txt(40, H - 62, 'G1・G2: 穴の中心距離（軸の向き・横の向き）　H1: フランジの長さ（モータの後ろ側の端 → 曲げの外側）', 10, 'fill="#333"'));
  out.push(txt(40, H - 44, 'H2: フランジの幅　H3: 内側の列の穴の中心 → フランジのモータの後ろ側の端', 10, 'fill="#333"'));
  out.push(txt(40, H - 26, 'E1・E2: 外側の列の左右の穴の中心 → ホイールの横の端（横の向きの距離）。E1 と E2 が同じなら、ホイールは2つの穴の真ん中にある', 10, 'fill="#333"'));
  out.push('</svg>');
  return out.join('\n');
}

// 採寸の図: F・I（穴のところの断面）、L（ホイールの外径）、M（イモネジ）、J（線の出口）
function measureMoreSvg() {
  const W = 820, H = 700;
  const out = [`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">`, `<rect width="${W}" height="${H}" fill="#ffffff"/>`,
    '<defs><marker id="a4" viewBox="0 0 10 10" refX="5" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0,0L10,5L0,10z" fill="#c03020"/></marker></defs>'];
  out.push(txt(20, 28, '採寸: F・I・L・M・J の測り方', 18, 'font-weight="bold"'));
  out.push(txt(20, 48, '形は説明のための絵で、寸法どおりではない。', 11, 'fill="#444"'));
  const red = 'stroke="#c03020" stroke-width="1.5" marker-start="url(#a4)" marker-end="url(#a4)"';
  const arrow = (x1, y1, x2, y2, s, tx, ty, anchor = 'start') => out.push(`<line x1="${f1(x1)}" y1="${f1(y1)}" x2="${f1(x2)}" y2="${f1(y2)}" ${red}/>`, txt(tx, ty, s, 13, `fill="#c03020" font-weight="bold" text-anchor="${anchor}"`));
  const head = (x, y, s) => out.push(`<rect x="${x}" y="${y}" width="380" height="300" fill="none" stroke="#ccc"/>`, txt(x + 10, y + 22, s, 13, 'font-weight="bold"'));
  const t = (x, y, s, extra = '') => out.push(txt(x, y, s, 10, extra.includes('fill=') ? extra : `fill="#333" ${extra}`));

  // (1) F・I: 穴のところで切った断面（ふつうの向き。上が取付面）
  { const x0 = 20, y0 = 64; head(x0, y0, 'F・I: 穴のところ（横から見た断面）');
    const fy = y0 + 110, ft = 22, hx = x0 + 200, hw = 22; // フランジの上の面、厚さ、穴の位置と幅
    out.push(`<rect x="${x0 + 40}" y="${fy}" width="${hx - hw / 2 - x0 - 40}" height="${ft}" fill="#8fa3c0" stroke="#3a4b65"/>`);
    out.push(`<rect x="${hx + hw / 2}" y="${fy}" width="${x0 + 340 - hx - hw / 2}" height="${ft}" fill="#8fa3c0" stroke="#3a4b65"/>`);
    out.push(`<path d="M${x0 + 50},${fy + ft + 40} Q${hx},${fy + ft - 8} ${x0 + 330},${fy + ft + 40} L${x0 + 330},${y0 + 215} L${x0 + 50},${y0 + 215} Z" fill="#c8c8c8" stroke="#555"/>`);
    t(hx, y0 + 200, 'モータの胴', 'text-anchor="middle"');
    t(x0 + 46, fy - 6, 'フランジ（上の面が取付面）');
    // ノギスのデプス
    out.push(`<rect x="${hx - 40}" y="${fy - 40}" width="80" height="12" fill="#e6e6e6" stroke="#666"/>`, `<line x1="${hx}" y1="${fy - 28}" x2="${hx}" y2="${fy + ft + 15}" stroke="#666" stroke-width="2"/>`);
    t(hx + 44, fy - 38, 'ノギスの尻を上の面に当て、'); t(hx + 44, fy - 24, 'デプスの棒を穴に下ろす');
    arrow(hx + 20, fy, hx + 20, fy + ft + 15, 'I', hx + 26, fy + 30);
    arrow(x0 + 30, fy, x0 + 30, fy + ft, 'F', x0 + 18, fy + 16, 'end');
    t(x0 + 30, y0 + 245, 'F: フランジの厚さ（縁をノギスのくちばしで挟む）');
    t(x0 + 30, y0 + 263, 'I: 上の面 → モータの胴（4 つの穴で）。I − F がすきま');
  }
  // (2) L: ホイールの外径
  { const x0 = 420, y0 = 64; head(x0, y0, 'L: ホイールの外径');
    const cx = x0 + 190, cy = y0 + 160, r = 90;
    out.push(`<circle cx="${cx}" cy="${cy}" r="${r}" fill="#4a4a4a" fill-opacity="0.85" stroke="#222"/>`, `<circle cx="${cx}" cy="${cy}" r="22" fill="#999" stroke="#444"/>`);
    for (let k = 0; k < 10; k++) { const a = (k * Math.PI) / 5; out.push(`<ellipse cx="${f1(cx + (r - 9) * Math.cos(a))}" cy="${f1(cy + (r - 9) * Math.sin(a))}" rx="9" ry="20" transform="rotate(${f1((a * 180) / Math.PI)} ${f1(cx + (r - 9) * Math.cos(a))} ${f1(cy + (r - 9) * Math.sin(a))})" fill="#777" stroke="#222"/>`); }
    arrow(cx - r, cy, cx + r, cy, 'L', cx, cy - 8, 'middle');
    t(x0 + 14, y0 + 284, 'ローラーの外側を、軸を通る線で挟む。90° 回してもう 1 回');
  }
  // (3) M: イモネジ
  { const x0 = 20, y0 = 380; head(x0, y0, 'M: ハブのイモネジが D カットの平らな面に当たっているか');
    const shaft = (cx, cy, ok) => {
      const r = 34, fl = 24; // 半径、平らな面までの距離（上側が平ら）
      const a = Math.acos(fl / r);
      out.push(`<circle cx="${cx}" cy="${cy}" r="54" fill="#bbb" stroke="#444"/>`);
      out.push(`<path d="M${f1(cx - r * Math.sin(a))},${f1(cy - fl)} A${r},${r} 0 1 0 ${f1(cx + r * Math.sin(a))},${f1(cy - fl)} Z" fill="#eee" stroke="#222"/>`);
      const ang = ok ? -90 : 30, rr = (ang * Math.PI) / 180, tip = ok ? fl : r;
      const ex = cx + 80 * Math.cos(rr), ey = cy + 80 * Math.sin(rr), tx2 = cx + tip * Math.cos(rr), ty2 = cy + tip * Math.sin(rr);
      out.push(`<line x1="${f1(ex)}" y1="${f1(ey)}" x2="${f1(tx2)}" y2="${f1(ty2)}" stroke="#806000" stroke-width="7"/>`);
      t(cx, cy + 84, ok ? '○ 平らな面に当たる' : '× 丸い所に当たる（滑る）', `text-anchor="middle" font-weight="bold" fill="${ok ? '#106030' : '#c03020'}"`);
    };
    shaft(x0 + 100, y0 + 150, true); shaft(x0 + 280, y0 + 150, false);
    t(x0 + 14, y0 + 266, 'イモネジを少しゆるめ、平らな面がネジ穴の真下に来るまでハブを回して締める');
    t(x0 + 14, y0 + 282, '（ハブは丸い穴なので、トルクはこのネジ 1 本だけで伝わる）');
  }
  // (4) J: 線の出口と長さ
  { const x0 = 420, y0 = 380; head(x0, y0, 'J1・J2: モータの線の出口と長さ');
    const motor = (mx, my, side) => {
      out.push(`<rect x="${mx}" y="${my}" width="120" height="60" fill="#c8c8c8" stroke="#555"/>`, `<rect x="${mx + 120}" y="${my + 4}" width="14" height="52" fill="#9bb" stroke="#455"/>`);
      t(mx + 60, my + 34, 'モータ', 'text-anchor="middle"'); t(mx + 127, my - 6, '後ろ', 'text-anchor="middle"');
      if (side) out.push(`<path d="M${mx + 127},${my + 60} C${mx + 127},${my + 90} ${mx + 150},${my + 95} ${mx + 200},${my + 95}" fill="none" stroke="#c03020" stroke-width="4"/>`);
      else out.push(`<path d="M${mx + 134},${my + 30} C${mx + 170},${my + 30} ${mx + 175},${my + 30} ${mx + 210},${my + 30}" fill="none" stroke="#c03020" stroke-width="4"/>`);
    };
    motor(x0 + 20, y0 + 50, false); t(x0 + 20, y0 + 130, '後ろの面から後ろへ出る');
    motor(x0 + 20, y0 + 160, true); t(x0 + 20, y0 + 280, '横（下・上）へ出る');
    t(x0 + 250, y0 + 70, 'J1: どちらか'); t(x0 + 250, y0 + 86, '（違えば言葉で）'); t(x0 + 250, y0 + 200, 'J2: 出口 →'); t(x0 + 250, y0 + 216, '線の先の長さ');
  }
  out.push('</svg>');
  return out.join('\n');
}

writeFileSync(join(HERE, 'concept-top.svg'), topSvg());
writeFileSync(join(HERE, 'concept-side.svg'), sideSvg());
writeFileSync(join(HERE, 'measure-side.svg'), measureSideSvg());
writeFileSync(join(HERE, 'measure-top.svg'), measureTopSvg());
writeFileSync(join(HERE, 'measure-more.svg'), measureMoreSvg());

console.log(notes.map((s) => '・' + s).join('\n'));
console.log('\n重さの内訳:');
for (const e of mass) console.log(`  ${e.name}\t${e.g.toFixed(0)}g\t(${e.x.toFixed(0)}, ${e.y.toFixed(0)}, ${e.z.toFixed(0)})\t${e.src}`);
if (errs.length) { console.log(`\n誤り ${errs.length} 件:`); for (const e of errs) console.log('  ✗ ' + e); process.exitCode = 1; } else console.log('\n誤り 0 件');
