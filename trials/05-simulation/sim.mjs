// 05 シミュレーション: 投げ方（頂点の高さ・距離）から飛行時間と落ちてくる角度を出し、
// 移動体が使える時間で何 m 動けるかと比べる。`node sim.mjs` で表を出し、fig/reach.svg を書き出す。
// 空気抵抗・跳ね出し・スリップは入れていない。
import { writeFileSync, mkdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const G = 9.81;

// ---- 入力（どこから来た値か） ----
const RELEASE_H = 1.2; // 手を離す高さ m（仮。胸のあたり）
const RELEASE_RANGE = [1.0, 1.4];
const RIM_H = 0.37; // 床からゴミ箱のてっぺん m（02 で測った）
const DELAY = 0.25; // 手を離してから移動体が動き出すまで s（overview.md の想定 0.2〜0.3。04 で測る）
const DELAY_RANGE = [0.2, 0.3];
const APEX = 1.6; // ふつうに投げたときの頂点 m（持ち主、2026-12-18「もの投げるなら大体 1.6m くらい」）
// 移動体（「加速度の上限＋最高速度」で近似。減速も同じ加速度）
const ROBOT = {
  fwd: { a: 4.2, v: 1.6, name: "前後", src: "03 で測った（段 G、10ms の記録）" },
  side: { a: 3.4, v: 1.3, name: "横", src: "見積もり（最高速は前の 0.87 倍、時定数は前と同じ 0.19 秒）" },
};
const NEED = [0.3, 0.8]; // 必要な横移動 m（overview.md の想定。04 で測る）
const TOL_ANY = 0.038; // 許せるずれ m（02: どの向きでも）
const APEXES = [1.4, 1.6, 1.8]; // 1.6m の前後も見る
const DISTS = [2.0, 2.5, 3.0];

// ---- 計算 ----
function throwOf(apex, dist, release = RELEASE_H) {
  const vz0 = Math.sqrt(2 * G * (apex - release));
  const tUp = vz0 / G;
  const tDown = Math.sqrt((2 * (apex - RIM_H)) / G);
  const T = tUp + tDown; // 手を離してから、てっぺんの高さを通るまで
  const vx = dist / T;
  const vzArr = G * tDown;
  const angle = (Math.atan(vx / vzArr) * 180) / Math.PI; // 真下からの角度
  return { T, vx, angle };
}
// 止まって待つ: 加速 → （最高速）→ 減速して止まる
function reachStop(t, { a, v }) {
  if (t <= 0) return 0;
  return t <= (2 * v) / a ? (a * t * t) / 4 : v * t - (v * v) / a;
}
// 通り過ぎながら受ける: 減速しない
function reachPass(t, { a, v }) {
  if (t <= 0) return 0;
  return t <= v / a ? (a * t * t) / 2 : v * t - (v * v) / (2 * a);
}

const f2 = (x) => x.toFixed(2);
console.log(`手を離す高さ ${RELEASE_H}m、てっぺん ${RIM_H}m、遅れ ${DELAY}s（${DELAY_RANGE.join("〜")}）\n`);
console.log("| 頂点 | 飛行時間 | 使える時間 | 止まって待つ: 横 | 前後 | 通り過ぎる: 横 | 距離 2m の角度 | 2.5m | 3m |");
console.log("|---|---|---|---|---|---|---|---|---|");
for (const H of APEXES) {
  const { T } = throwOf(H, 2);
  const t = T - DELAY;
  const ang = DISTS.map((d) => `${throwOf(H, d).angle.toFixed(0)}°`);
  console.log(
    `| ${H}m | ${f2(T)}s | ${f2(t)}s | ${f2(reachStop(t, ROBOT.side))}m | ${f2(reachStop(t, ROBOT.fwd))}m | ${f2(reachPass(t, ROBOT.side))}m | ${ang.join(" | ")} |`,
  );
}
const best = throwOf(APEX, 2);
console.log(`\n遅れの幅（頂点 ${APEX}m）:`);
for (const d of DELAY_RANGE) {
  const t = best.T - d;
  console.log(`  遅れ ${d}s → 使える ${f2(t)}s、横 ${f2(reachStop(t, ROBOT.side))}m、前後 ${f2(reachStop(t, ROBOT.fwd))}m`);
}
console.log(`手を離す高さの幅（頂点 ${APEX}m、遅れ ${DELAY}s）:`);
for (const r of RELEASE_RANGE) {
  const t = throwOf(APEX, 2, r).T - DELAY;
  console.log(`  ${r}m → 使える ${f2(t)}s、横 ${f2(reachStop(t, ROBOT.side))}m、前後 ${f2(reachStop(t, ROBOT.fwd))}m`);
}
const R_OPEN = 0.1075, DIAG = Math.hypot(0.061, 0.033);
console.log(`距離ごとの落ちてくる角度と、許せるずれ（どの向きでも / 立ったまま。投げる向き。頂点 ${APEX}m）:`);
for (const d of [1.5, 2.0, 2.5, 3.0]) {
  const a = throwOf(APEX, d).angle, c = Math.cos((a * Math.PI) / 180);
  console.log(`  ${d}m → ${a.toFixed(0)}°、±${((R_OPEN * c - DIAG) * 1000).toFixed(0)}mm / ±${((R_OPEN * c - 0.033) * 1000).toFixed(0)}mm`);
}
console.log(`\n通り過ぎながら受けるとき、時刻が 20ms ずれると横の最高速で ${(ROBOT.side.v * 0.02 * 1000).toFixed(0)}mm ずれる（許せるずれ ±${TOL_ANY * 1000}mm）`);
console.log(`倒れ始める横の加速度（03 の見積もり、缶入り）0.53g = ${(0.53 * G).toFixed(1)}m/s²、前の加速 ${ROBOT.fwd.a}m/s² = ${(ROBOT.fwd.a / G).toFixed(2)}g`);

// ---- 図: 使える時間と、止まって待てる距離 ----
const W = 680, Hh = 430;
const m = { l: 64, r: 160, t: 72, b: 78 };
const X0 = 0.3, X1 = 1.0, Y0 = 0, Y1 = 0.9; // 使える時間の幅は、頂点 1.4〜1.8m より広く取る
const px = (x) => m.l + ((x - X0) / (X1 - X0)) * (W - m.l - m.r);
const py = (y) => Hh - m.b - ((y - Y0) / (Y1 - Y0)) * (Hh - m.t - m.b);
const TXT = "#191919", TXT2 = "#666666", GRID = "#e5e5e5";
const COL = { side: "#f47230", fwd: "#257de0" }; // 系列 2・1（dataviz の既定の色）
const font = `font-family="Yu Gothic UI, Meiryo, sans-serif"`;
const s = [];
s.push(`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${Hh}" viewBox="0 0 ${W} ${Hh}" ${font}>`);
s.push(`<rect width="${W}" height="${Hh}" fill="#ffffff"/>`);
s.push(`<text x="${m.l}" y="24" font-size="15" font-weight="bold" fill="${TXT}">使える時間と、止まって待てる距離</text>`);
s.push(`<text x="${m.l}" y="42" font-size="11" fill="${TXT2}">移動体が使える時間 = てっぺんの高さを通るまでの飛行時間 − 遅れ ${DELAY}s</text>`);
// 必要な横移動の帯
s.push(`<rect x="${px(X0)}" y="${py(NEED[1])}" width="${px(X1) - px(X0)}" height="${py(NEED[0]) - py(NEED[1])}" fill="#000" fill-opacity="0.06"/>`);
s.push(`<text x="${px(0.66) + 6}" y="${py(NEED[1]) + 14}" font-size="11" fill="${TXT2}">必要な横移動の想定 ${NEED[0]}〜${NEED[1]}m（測っていない）</text>`);
// 格子と目盛り
for (let y = 0; y <= Y1 + 1e-9; y += 0.1) {
  s.push(`<line x1="${px(X0)}" x2="${px(X1)}" y1="${py(y)}" y2="${py(y)}" stroke="${GRID}" stroke-width="1"/>`);
  s.push(`<text x="${px(X0) - 8}" y="${py(y) + 4}" font-size="11" fill="${TXT2}" text-anchor="end">${y.toFixed(1)}</text>`);
}
for (let x = X0; x <= X1 + 1e-9; x += 0.1) {
  s.push(`<text x="${px(x)}" y="${py(0) + 18}" font-size="11" fill="${TXT2}" text-anchor="middle">${x.toFixed(1)}</text>`);
}
s.push(`<line x1="${px(X0)}" x2="${px(X1)}" y1="${py(0)}" y2="${py(0)}" stroke="${TXT2}" stroke-width="1"/>`);
s.push(`<text x="${(px(X0) + px(X1)) / 2}" y="${py(0) + 38}" font-size="12" fill="${TXT}" text-anchor="middle">使える時間（秒）</text>`);
s.push(`<text x="18" y="${(py(0) + py(Y1)) / 2}" font-size="12" fill="${TXT}" text-anchor="middle" transform="rotate(-90 18 ${(py(0) + py(Y1)) / 2})">止まって待てる距離（m）</text>`);
// 頂点の高さごとの使える時間
for (const H of APEXES) {
  const t = throwOf(H, 2).T - DELAY;
  s.push(`<line x1="${px(t)}" x2="${px(t)}" y1="${py(0)}" y2="${py(Y1)}" stroke="${TXT2}" stroke-width="1" stroke-dasharray="3 3"/>`);
  s.push(`<text x="${px(t)}" y="${py(Y1) - 4}" font-size="11" fill="${TXT}" text-anchor="middle">頂点 ${H.toFixed(1)}m</text>`);
}
// 距離の線
for (const k of ["fwd", "side"]) {
  const pts = [];
  for (let t = X0; t <= X1 + 1e-9; t += 0.01) pts.push(`${px(t).toFixed(1)},${py(reachStop(t, ROBOT[k])).toFixed(1)}`);
  s.push(`<polyline points="${pts.join(" ")}" fill="none" stroke="${COL[k]}" stroke-width="2" stroke-linejoin="round"/>`);
  const yEnd = reachStop(X1, ROBOT[k]);
  s.push(`<circle cx="${px(X1)}" cy="${py(yEnd)}" r="4" fill="${COL[k]}" stroke="#fff" stroke-width="2"/>`);
  s.push(`<text x="${px(X1) + 8}" y="${py(yEnd) + 4}" font-size="12" fill="${TXT}">${ROBOT[k].name}（${ROBOT[k].a}m/s²・${ROBOT[k].v}m/s）</text>`);
}
s.push(`<text x="${m.l}" y="${Hh - 14}" font-size="10" fill="${TXT2}">前後は 03 の測定、横は見積もり。遅れ ${DELAY}s は想定（04 で測る）。手を離す高さ ${RELEASE_H}m、てっぺん ${RIM_H}m、空気抵抗なし</text>`);
s.push(`</svg>`);
mkdirSync(join(here, "fig"), { recursive: true });
writeFileSync(join(here, "fig", "reach.svg"), s.join("\n") + "\n");
console.log("\nfig/reach.svg を書き出した");
