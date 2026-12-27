const clamp=(v,a=0,b=1)=>Math.max(a,Math.min(b,v));
function rngFrom(seed) { let a = (seed >>> 0) || 1; return () => { a = a + 0x6D2B79F5 | 0; let t = Math.imul(a ^ a >>> 15, 1 | a); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; }; }
function hash32(n) { n = Math.imul((n | 0) ^ 0x9e3779b9, 0x85ebca6b); n ^= n >>> 13; n = Math.imul(n, 0xc2b2ae35); n ^= n >>> 16; return n >>> 0; }
function shuffled(arr, r) { const a = arr.slice(); for (let i = a.length - 1; i > 0; i--) { const j = Math.floor(r() * (i + 1)); [a[i], a[j]] = [a[j], a[i]]; } return a; }
const rand = (a, b) => a + Math.random() * (b - a);
const DIRS4 = [[1, 0], [-1, 0], [0, 1], [0, -1]];

/* ---------- 1. puzzle data ---------- */
const PUZZLES = [{"n":4,"sets":[["111/001/001","11/11/11","01/01/01/11","0010/0010/1111","1111/1000/1000"],["111/011","10/10/10/11","111/111","111/110","11/10/10/10"],["01/01/11/01","110/110/111","111/001","011/110/010","010/111/100"],["111/001/001/001","011/111","100/111/100","110/100/111","111/111"],["11/10","11/11/11","0001/0011/1111","111/001/001/001","11/11/01/01"],["0100/1111","11/11/10","11/11/11","0100/0100/1111","011/111"],["100/110/111","1/1/1/1","111/011/001","111/001/001/001","111/100/100/100"],["111/111","1/1/1","1111/0111","011/011/111","11/10"]],"answers":[[[[0,0],[0,1],[2,0]]],[[[1,2],[0,0],[1,0]]],[[[2,0],[0,1],[0,0]]],[[[1,0],[0,2],[0,0]]],[[[2,0],[0,0],[0,1]]],[[[0,2],[0,0],[2,0]]],[[[0,1],[3,0],[0,0]],[[1,1],[0,0],[1,0]]],[[[1,2],[0,1],[0,0]]]]},{"n":4,"sets":[["11/11","111","10/11/01","1111/0001","11/10","1111"],["001/111","11/11","1/1/1/1","10/10/11","100/111","111/010"],["010/111","1/1/1","111/001","110/011/001","01/01/11","10/11"],["1/1/1","10/10/11","1111/0100","01/11/01","01/01/01/11","01/11/01/01"],["10/11","1111/0001","1111","110/011","1/1/1/1","11/01"],["11/01/01","01/11/11","10/10/11","11/10","11/10/10/10","100/111"],["111/010","01/11/01","010/111","10/11/10","001/111","11/11"],["110/111","11/01","111","10/11/10/10","111/011","0100/1111"]],"answers":[[[[0,1],[0,3],[2,1],[0,0]]],[[[1,2],[2,0],[0,0],[1,0]],[[0,2],[1,0],[3,0],[0,0]]],[[[0,2],[0,0],[1,0],[1,1]]],[[[3,1],[0,1],[0,0],[1,1]]],[[[0,2],[0,1],[0,0],[1,2]],[[0,1],[0,0],[0,3],[1,1]]],[[[2,0],[0,1],[2,1],[0,0]],[[0,0],[2,1],[0,1],[2,0]]],[[[0,0],[2,0],[1,2],[0,1]],[[1,0],[2,1],[0,2],[0,0]]],[[[1,2],[2,1],[1,0],[0,0]]]]},{"n":5,"sets":[["100/100/111/001","111/011/011","11/11/11/11","1111","0011/1111","01/11/11/11"],["111/111/100","11/11/11","00001/11111","0110/1111","1110/0111","011/111/110"],["01/11/11/11","10/11/11","011/110/010/010","11111/11000","11/01/11/01","11/10/11/11"],["01/01/01/01/11","111/101/101","1/1/1/1/1","010/010/111/110","110/111/100/100","001/011/111"],["110/111/100","111/011","011/110/111","011/111/011","011/111/001/001","1111/1010"],["11/11/11/11","11/11","111/100/100/100","110/110/111","110/111/110","11/11/11"],["11111/10100/10000","001/001/111","010/011/110/110","011/010/110","01/01/11/01","011/011/111/001"],["10/11/11/11","10/10/11/11","01/11/11/01/01","1111/0100","100/111/100/100","0001/0001/0111/1100"]],"answers":[[[[2,1],[2,0],[0,0],[0,4]]],[[[0,0],[3,0],[0,3],[0,2]]],[[[3,1],[0,2],[1,1],[0,0]]],[[[2,0],[0,0],[4,0],[0,1]],[[3,0],[1,0],[0,0],[1,1]]],[[[0,0],[2,0],[0,2],[2,2]]],[[[3,1],[0,0],[2,0],[0,2]]],[[[0,0],[2,2],[0,1],[2,1]]],[[[0,1],[2,1],[3,0],[0,0]]]]},{"n":5,"sets":[["011/010/110","101/111","11/01/01","1111/0001/0001","10/11/10/10","010/011/111","11111","10/11/11/01"],["111","11000/11111","11/10/10","111/011","1111/0001/0001","10/11/10/10","001/111/111","01/11/10"],["11/11","111/011","10/11","011/011/110","001/111/111","10/11/11/10","11/10/10/10","10/10/10/11"],["1100/1111","11/01/01","010/111/001","10/11","110/110/111","011/111/110","1111/1000/1000","10/11/10"],["100/111","100/111/011","01/01/11/01","1111/0111","10/11","0100/1111","111/111/001","110/011"],["111/100","11/11/11","11/11/01","10/11/11","011/111","01/11/01","001/001/111","111/001/001"],["10/10/11","11/10/10/11","010/011/001/111","111/110","1/1/1","1111/0010","10/10/10/11","010/111/001/011"],["10/10/11","11/11/01/01","01/11/01","110/111","111/110/100","11111","100/110/011","01/11/11/01"]],"answers":[[[[0,2],[2,3],[2,1],[1,0],[0,0]]],[[[2,0],[0,3],[0,0],[1,2],[1,1]]],[[[0,3],[0,0],[0,1],[2,0],[2,2]]],[[[0,3],[3,0],[2,2],[2,0],[0,0]]],[[[0,3],[0,1],[3,0],[0,0],[3,3]]],[[[0,0],[3,0],[1,1],[0,2],[2,3]]],[[[3,2],[0,0],[0,1],[2,0],[4,1]]],[[[0,2],[0,0],[3,1],[2,3],[2,0]],[[3,2],[3,0],[1,1],[0,3],[0,0]]]]},{"n":6,"sets":[["0011/1110","001/111/111","110/110/011","100/111/111","1111","0001/1111/0110","110/011/001","001/001/011/111","1110/0010/0011"],["110/011/011/010","110/111/111","001/111","110/110/111","11/01/01","1011/1110","010/111/110/100","11/10/11/01","1100/1110/0011/0001"],["0111/1111","111/011","100/111/110","0110/1100/0111","0100/1111/0011","111/100","1100/1111","11/11/10/10/10","0001/0011/1110"],["11/11","110/010/011","011/011/111","1111/1100/0100","111/111","100/100/111/100/100","0010/1110/0011","1111/0011/0001","0100/1111"],["010/110/100/111","11/11/11","100/111/111","1111","010/011/111/001","001/111/001","110/110/011/010","1111/1110","100/111/010"],["11/11/11/01","010/110/011","1111/1110","11/10/10/10","11/11/11","111/111","010/011/111","10/10/11/10","1100/1111/1000"],["1111/1111","111/001","1000/1110/1111","1110/0111/0001","11/11","10/11/11","0111/0110/1100","010/111/001","1110/0110/0011"],["111/111","100/110/010/011","10/10/11/10","11111/00001","01/11/11/11","001/011/111","1110/0111/0010","11/10/11/10","111/011/010/010"]],"answers":[[[[2,0],[3,3],[0,1],[0,3],[0,0],[2,1]]],[[[2,0],[0,0],[3,4],[0,3],[4,0],[2,3]]],[[[2,4],[3,0],[0,3],[0,1],[2,1],[0,0]]],[[[1,4],[0,0],[3,1],[2,0],[3,4],[0,1]],[[4,4],[0,0],[3,1],[2,0],[1,4],[0,1]]],[[[2,2],[0,3],[0,0],[1,0],[3,2],[3,0]]],[[[4,0],[2,1],[0,0],[0,2],[1,3],[3,4]]],[[[2,0],[3,2],[0,3],[0,2],[0,0],[4,3]],[[0,4],[3,0],[0,1],[0,0],[4,4],[4,1]],[[2,4],[3,0],[0,1],[0,0],[0,4],[4,1]],[[0,0],[3,2],[0,3],[0,2],[4,0],[4,3]]],[[[2,1],[0,0],[0,2],[1,0],[4,2],[1,3]]]]},{"n":7,"sets":[["11/11/11/10","11111/01010","101/111/111","0100/1111/0100","001/111/111","1110/1111","0010/0011/0110/1100","111/011/001/001","010/011/111","11/11/10/11","001/001/111/011/001"],["110/110/111","100/100/100/100/111","11111/00001/00001","11/11/11","1110/0110/0011","11/11/01/11","1100/1110/0111","110/111/100","101/111/110","011/011/110/010","010/011/110/110"],["11/11/11/01","11111/00111","10/11/11","001/011/011/111","111/110/110","11/10/10/10/11","011/011/111","00100/00110/11111","0011/0111/1110","110/111/011/001","100/100/111/110"],["11/11/10/10/10","00100/11111","010/011/011/110","11/11/11/01/01","0100/1111/0011","01/01/01/11/11","11/11/11/10","1110/0110/0111","0111/1111/0010","0001/0001/1111/0010","100/110/110/111"],["1110/1111","111/101/100","0001/0111/1111","0100/1100/0111/0011","10/11/11/11","1111/1110/1000","11111","11/11/11/11","110/110/011","111/110","100/110/111/011"],["110/111/110/010","0011/0111/1100","11111/01101","00010/11111/01100","0011/1111","101/111","1010/1111/0100","1000/1110/0111/0001","1000/1000/1111/1100","010/110/011/011","0111/1110/1100"],["1000/1101/0111","1111/1110","10/11/01/01/11","0111/1111","1111/0110/0010","11/01/01/01/01","10000/11111/10000/10000","00001/01111/11100","111/011/011","11/11/10/11","0001/1001/1111"],["1000/1000/1100/0111","11/01/11/10/10","111/111/010","10/10/11","01/11/01/11/11","110/111/110/100","010/110/111/110","111/011/001/001","011/110/100/110","01/11/01/11/01","01/01/11/11/10"]],"answers":[[[[0,0],[2,0],[4,1],[2,3],[4,4],[0,5],[0,1]]],[[[1,3],[0,2],[2,0],[5,4],[3,1],[3,3],[0,0]]],[[[0,1],[0,0],[0,4],[4,3],[3,3],[2,2],[4,0]]],[[[0,0],[0,5],[0,2],[2,0],[3,4],[5,0],[4,0]]],[[[0,4],[4,0],[0,1],[3,3],[5,1],[0,0],[0,6]]],[[[0,0],[3,3],[2,0],[2,1],[3,5],[0,5],[0,3]]],[[[0,1],[1,5],[4,2],[3,0],[0,0],[5,2],[0,3]]],[[[1,3],[2,0],[4,0],[0,4],[5,2],[0,0],[3,2]]]]}];
const TIERS = [{ n: 4, k: 3, left: 2 }, { n: 4, k: 4, left: 2 }, { n: 5, k: 4, left: 2 }, { n: 5, k: 5, left: 3 }, { n: 6, k: 6, left: 3 }, { n: 7, k: 7, left: 4 }];
const RAMP = [0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5];
const POST_W = [0.05, 0.07, 0.16, 0.2, 0.24, 0.28];
const SET_ORDER = TIERS.map((_, t) => shuffled([0, 1, 2, 3, 4, 5, 6, 7], rngFrom(hash32(t * 101 + 7))));
const MAX_EXTENT = 5;

function decode(form, t) {
  const cells = [];
  form.split('/').forEach((r, y) => [...r].forEach((c, x) => { if (c === '1') cells.push([(t & 1 ? y : x) * (t & 2 ? -1 : 1), (t & 1 ? x : y) * (t & 4 ? -1 : 1)]); }));
  const mx = Math.min(...cells.map(p => p[0])), my = Math.min(...cells.map(p => p[1]));
  return cells.map(([x, y]) => [x - mx, y - my]);
}
function outlineLoops(cells) {
  const keys = new Set(cells.map(p => p.join(','))), edges = new Map();
  const edge = (x, y, a, b) => { const k = x + ',' + y; if (!edges.has(k)) edges.set(k, []); edges.get(k).push([a, b]); };
  for (const [x, y] of cells) {
    if (!keys.has(x + ',' + (y - 1))) edge(x, y, x + 1, y);
    if (!keys.has((x + 1) + ',' + y)) edge(x + 1, y, x + 1, y + 1);
    if (!keys.has(x + ',' + (y + 1))) edge(x + 1, y + 1, x, y + 1);
    if (!keys.has((x - 1) + ',' + y)) edge(x, y + 1, x, y);
  }
  const loops = [];
  while (edges.size) {
    const start = edges.keys().next().value; let key = start; const pts = [];
    do { pts.push(key.split(',').map(Number)); const es = edges.get(key); key = es.pop().join(','); if (!es.length) edges.delete(pts[pts.length - 1].join(',')); } while (key !== start);
    loops.push(pts.filter((b, i) => { const a = pts[(i + pts.length - 1) % pts.length], c = pts[(i + 1) % pts.length]; return a[0] !== c[0] && a[1] !== c[1]; }));
  }
  return loops;
}
function tierOf(L) {
  if (L <= RAMP.length) return RAMP[L - 1];
  const r = rngFrom(hash32(L * 7919 + 13))(); let acc = 0;
  for (let i = 0; i < POST_W.length; i++) { acc += POST_W[i]; if (r < acc) return i; }
  return 5;
}
function cutsFor(L, tier) { if (L <= 1) return 0; return tier >= 4 ? 2 : 1; }
function levelSpec(L, rerollSeed) {
  const tier = tierOf(L); let idx = 0;
  if (L <= RAMP.length) idx = RAMP.slice(0, L - 1).filter(x => x === tier).length;
  else { idx = 3; for (let l = RAMP.length + 1; l < L; l++) if (tierOf(l) === tier) idx++; }
  const seed = rerollSeed === undefined ? hash32(L * 977 + 3) : hash32((rerollSeed|0) ^ Math.imul(L, 0x45d9f3b));
  const cuts = cutsFor(L, tier);
  if (idx < 8) return { L, tier, cuts, src: 'data', set: seed % 8, t: rngFrom(seed ^ 0x7f4a7c15)() * 8 | 0, seed };
  return { L, tier, cuts, src: 'gen', seed };
}
function normCells(cells) {
  const mx = Math.min(...cells.map(c => c[0])), my = Math.min(...cells.map(c => c[1]));
  const cs = cells.map(([x, y]) => [x - mx, y - my]);
  return { cells: cs, w: Math.max(...cs.map(c => c[0])) + 1, h: Math.max(...cs.map(c => c[1])) + 1, x0: mx, y0: my };
}
function partition(n, k, r) {
  const N = n * n, owner = new Int8Array(N).fill(-1), size = new Array(k).fill(0);
  const order = shuffled([...Array(N).keys()], r); const seeds = [];
  let minD = Math.max(1, Math.round(n / Math.sqrt(k)));
  while (minD >= 0) {
    seeds.length = 0;
    for (const c of order) { if (seeds.length === k) break; if (seeds.every(s => Math.abs(s % n - c % n) + Math.abs((s / n | 0) - (c / n | 0)) > minD)) seeds.push(c); }
    if (seeds.length === k) break; minD--;
  }
  if (seeds.length < k) return null;
  seeds.forEach((c, i) => { owner[c] = i; size[i] = 1; });
  let rem = N - k;
  while (rem > 0) {
    const cands = [];
    for (let c = 0; c < N; c++) {
      if (owner[c] !== -1) continue; const x = c % n, y = c / n | 0;
      const nb = []; if (x > 0) nb.push(c - 1); if (x < n - 1) nb.push(c + 1); if (y > 0) nb.push(c - n); if (y < n - 1) nb.push(c + n);
      for (const d of nb) if (owner[d] >= 0) cands.push([owner[d], c]);
    }
    if (!cands.length) return null;
    let tot = 0; const ws = cands.map(([o]) => { const w = 1 / Math.pow(size[o], 1.7); tot += w; return w; });
    let pick = r() * tot, i = 0; while (i < ws.length - 1 && pick > ws[i]) { pick -= ws[i]; i++; }
    const [o, c] = cands[i]; owner[c] = o; size[o]++; rem--;
  }
  const regions = Array.from({ length: k }, () => []);
  for (let c = 0; c < N; c++) regions[owner[c]].push([c % n, c / n | 0]);
  return regions;
}
function randomPoly(size, r) {
  for (let tries = 0; tries < 60; tries++) {
    const cells = [[0, 0]], has = new Set(['0,0']);
    while (cells.length < size) {
      const cand = [];
      for (const [x, y] of cells) for (const [dx, dy] of DIRS4) {
        const k = (x + dx) + ',' + (y + dy); if (has.has(k)) continue;
        let nb = 0; for (const [ex, ey] of DIRS4) if (has.has((x + dx + ex) + ',' + (y + dy + ey))) nb++;
        cand.push([x + dx, y + dy, nb]);
      }
      let tot = 0; const ws = cand.map(c => { const w = c[2] === 1 ? 1 : 2.2; tot += w; return w; });
      let pick = r() * tot, i = 0; while (i < ws.length - 1 && pick > ws[i]) { pick -= ws[i]; i++; }
      cells.push([cand[i][0], cand[i][1]]); has.add(cand[i][0] + ',' + cand[i][1]);
    }
    const nc = normCells(cells); if (nc.w <= 5 && nc.h <= 5) return nc;
  }
  return normCells([[0, 0], [1, 0], [2, 0], [2, 1]]);
}
function shapeKey(cells) { // rotation/reflection invariant key
  let best = null;
  for (let t = 0; t < 8; t++) {
    let c = cells.map(([x, y]) => { let a = x, b = y; if (t & 1) [a, b] = [b, a]; if (t & 2) a = -a; if (t & 4) b = -b; return [a, b]; });
    const mx = Math.min(...c.map(p => p[0])), my = Math.min(...c.map(p => p[1]));
    const k = JSON.stringify(c.map(([a, b]) => [a - mx, b - my]).sort((p, q) => p[1] - q[1] || p[0] - q[0]));
    if (best === null || k < best) best = k;
  }
  return best;
}
function generatePuzzle(spec) {
  const { n, k, left } = TIERS[spec.tier]; const r = rngFrom(spec.seed);
  const maxSize = Math.min(9, Math.ceil(n * n / k * 1.55)), minSize = 3;
  for (let attempt = 0; attempt < 600; attempt++) {
    const regions = partition(n, k, r); if (!regions) continue;
    const shapes = regions.map(normCells);
    if (shapes.some(s => s.cells.length < minSize || s.cells.length > maxSize || s.w > 5 || s.h > 5)) continue;
    const keys = shapes.map(s => shapeKey(s.cells)); if (new Set(keys).size < shapes.length - 1) continue;
    const decoys = [];
    for (let i = 0; i < left; i++) {
      const base = shapes[r() * shapes.length | 0].cells.length;
      const size = clamp(base + (r() < 0.5 ? 0 : r() < 0.5 ? -1 : 1), minSize, maxSize);
      decoys.push(randomPoly(size, r));
    }
    const pieces = shapes.map(s => ({ cells: s.cells, w: s.w, h: s.h, sols: [{ x: s.x0, y: s.y0 }] }))
      .concat(decoys.map(d => ({ cells: d.cells, w: d.w, h: d.h, sols: [null] })));
    return { n, pieces };
  }
  return dataPuzzle({ tier: spec.tier, set: spec.seed % 8, t: spec.seed % 8 });
}
function dataPuzzle(spec) {
  const st = PUZZLES[spec.tier], set = st.sets[spec.set], t = spec.t;
  const pieces = set.map((form, fi) => {
    const cells = decode(form, t), w = Math.max(...cells.map(c => c[0])) + 1, h = Math.max(...cells.map(c => c[1])) + 1;
    const sols = st.answers[spec.set].map(layout => { const p = layout[fi]; if (!p) return null; const [x, y] = t & 1 ? [p[1], p[0]] : p; return { x: t & 2 ? st.n - x - w : x, y: t & 4 ? st.n - y - h : y }; });
    return { cells, w, h, sols };
  });
  return { n: st.n, pieces };
}

/* ---------- 1b. cutting: seams, parts ---------- */
// A cut is one straight seam across the whole block: 'v' = between columns k-1|k, 'h' = between rows k-1|k.
function splitBySeam(cells, axis, k) {
  const key = c => c[0] + ',' + c[1];
  const map = new Map(cells.map(c => [key(c), c]));
  const sideOf = c => ((axis === 'v' ? c[0] : c[1]) >= k ? 1 : 0);
  const seen = new Set(), parts = [];
  for (const c of cells) {
    if (seen.has(key(c))) continue;
    const comp = [], st = [c], sd = sideOf(c); seen.add(key(c));
    while (st.length) {
      const [x, y] = st.pop(); comp.push([x, y]);
      for (const [dx, dy] of DIRS4) { const nk = (x + dx) + ',' + (y + dy); if (seen.has(nk) || !map.has(nk)) continue; const nc = map.get(nk); if (sideOf(nc) !== sd) continue; seen.add(nk); st.push(nc); }
    }
    parts.push({ side: sd, cells: comp });
  }
  return parts;
}
function shapeOf(cells) {
  const cs = cells.slice().sort((a, b) => a[1] - b[1] || a[0] - b[0]);
  const ax = cs[0][0], ay = cs[0][1];
  const offs = new Int8Array(cs.length * 2);
  cs.forEach(([x, y], i) => { offs[i * 2] = x; offs[i * 2 + 1] = y; }); // origin-relative; placed at (target - anchor)
  return { offs, ax, ay, area: cs.length };
}
function partsFor(cells, axis, k) {
  return splitBySeam(cells, axis, k).map(pc => { const nc = normCells(pc.cells); return { cells: nc.cells, w: nc.w, h: nc.h, x0: nc.x0, y0: nc.y0, side: pc.side, shape: shapeOf(nc.cells) }; });
}
function cutOptions(cells, w, h) {
  const opts = [];
  for (let k = 1; k < w; k++) opts.push({ axis: 'v', k, parts: partsFor(cells, 'v', k) });
  for (let k = 1; k < h; k++) opts.push({ axis: 'h', k, parts: partsFor(cells, 'h', k) });
  return opts;
}

/* ---------- 1c. solver: exact cover with optional one-seam cuts ---------- */
// units: { kind:'whole', shape, cuts:[{axis,k,parts:[{shape,...}]}]|null, minPart } | { kind:'part', shape }
function solverUnit(cells, w, h, cuttable) {
  const u = { kind: cuttable === 'part' ? 'part' : 'whole', shape: shapeOf(cells), cuts: null, minPart: 99 };
  if (cuttable === true) { u.cuts = cutOptions(cells, w, h); for (const c of u.cuts) for (const p of c.parts) u.minPart = Math.min(u.minPart, p.shape.area); }
  return u;
}
function solveTiling(n, occ, unitsIn, cutsLeft, limit = 300000) {
  const N = n * n, grid = new Uint8Array(N); if (occ) grid.set(occ);
  const order = unitsIn.map((u, i) => i).sort((a, b) => unitsIn[b].shape.area - unitsIn[a].shape.area);
  const units = order.map(i => unitsIn[i]);
  const U = units.length, used = new Uint8Array(U), cutSel = new Int16Array(U).fill(-1);
  const pused = units.map(u => u.cuts ? new Uint8Array(Math.max(1, ...u.cuts.map(c => c.parts.length))) : null);
  const sol = []; let nodes = 0, aborted = false;
  const fits = (sh, ox, oy) => { const o = sh.offs; for (let j = 0; j < o.length; j += 2) { const x = ox + o[j], y = oy + o[j + 1]; if (x < 0 || y < 0 || x >= n || y >= n || grid[y * n + x]) return false; } return true; };
  const put = (sh, ox, oy, v) => { const o = sh.offs; for (let j = 0; j < o.length; j += 2) grid[(oy + o[j + 1]) * n + ox + o[j]] = v; };
  function minArea(cl) {
    let m = 99;
    for (let i = 0; i < U; i++) {
      const u = units[i];
      if (u.kind === 'part') { if (!used[i] && u.shape.area < m) m = u.shape.area; continue; }
      if (cutSel[i] >= 0) { const ps = u.cuts[cutSel[i]].parts; for (let j = 0; j < ps.length; j++) if (!pused[i][j] && ps[j].shape.area < m) m = ps[j].shape.area; continue; }
      if (used[i]) continue;
      if (u.shape.area < m) m = u.shape.area;
      if (cl > 0 && u.cuts && u.minPart < m) m = u.minPart;
    }
    return m;
  }
  const seen = new Uint8Array(N), stack = new Int16Array(N);
  function regionsOK(m) {
    if (m <= 1) return true;
    seen.fill(0);
    for (let s = 0; s < N; s++) {
      if (grid[s] || seen[s]) continue;
      let top = 0, cnt = 0; stack[top++] = s; seen[s] = 1;
      while (top) {
        const c = stack[--top]; cnt++; const x = c % n, y = (c / n) | 0;
        if (x > 0 && !grid[c - 1] && !seen[c - 1]) { seen[c - 1] = 1; stack[top++] = c - 1; }
        if (x < n - 1 && !grid[c + 1] && !seen[c + 1]) { seen[c + 1] = 1; stack[top++] = c + 1; }
        if (y > 0 && !grid[c - n] && !seen[c - n]) { seen[c - n] = 1; stack[top++] = c - n; }
        if (y < n - 1 && !grid[c + n] && !seen[c + n]) { seen[c + n] = 1; stack[top++] = c + n; }
      }
      if (cnt < m) return false;
    }
    return true;
  }
  function rec(i0, cl) {
    if (++nodes > limit) { aborted = true; return false; }
    let i = i0; while (i < N && grid[i]) i++;
    if (i >= N) return true;
    if (!regionsOK(minArea(cl))) return false;
    const tx = i % n, ty = (i / n) | 0;
    for (let ui = 0; ui < U; ui++) {
      const u = units[ui];
      if (u.kind === 'part') {
        if (used[ui]) continue; const sh = u.shape, ox = tx - sh.ax, oy = ty - sh.ay;
        if (!fits(sh, ox, oy)) continue;
        used[ui] = 1; put(sh, ox, oy, 1); sol.push({ ui, x: ox, y: oy });
        if (rec(i + 1, cl)) return true;
        sol.pop(); put(sh, ox, oy, 0); used[ui] = 0; if (aborted) return false; continue;
      }
      if (cutSel[ui] >= 0) {
        const ps = u.cuts[cutSel[ui]].parts;
        for (let j = 0; j < ps.length; j++) {
          if (pused[ui][j]) continue; const sh = ps[j].shape, ox = tx - sh.ax, oy = ty - sh.ay; if (!fits(sh, ox, oy)) continue;
          pused[ui][j] = 1; put(sh, ox, oy, 1); sol.push({ ui, cut: cutSel[ui], part: j, x: ox, y: oy });
          if (rec(i + 1, cl)) return true;
          sol.pop(); put(sh, ox, oy, 0); pused[ui][j] = 0; if (aborted) return false;
        }
        continue;
      }
      if (used[ui]) continue;
      { const sh = u.shape, ox = tx - sh.ax, oy = ty - sh.ay;
        if (fits(sh, ox, oy)) { used[ui] = 1; put(sh, ox, oy, 1); sol.push({ ui, x: ox, y: oy }); if (rec(i + 1, cl)) return true; sol.pop(); put(sh, ox, oy, 0); used[ui] = 0; if (aborted) return false; } }
      if (cl > 0 && u.cuts) {
        for (let c = 0; c < u.cuts.length; c++) {
          const ps = u.cuts[c].parts;
          for (let j = 0; j < ps.length; j++) {
            const sh = ps[j].shape, ox = tx - sh.ax, oy = ty - sh.ay; if (!fits(sh, ox, oy)) continue;
            cutSel[ui] = c; pused[ui].fill(0); pused[ui][j] = 1; put(sh, ox, oy, 1); sol.push({ ui, cut: c, part: j, x: ox, y: oy });
            if (rec(i + 1, cl - 1)) return true;
            sol.pop(); put(sh, ox, oy, 0); pused[ui][j] = 0; cutSel[ui] = -1; if (aborted) return false;
          }
        }
      }
    }
    return false;
  }
  const ok = rec(0, cutsLeft);
  return { ok, sol: ok ? sol.map(e => ({ ...e, ui: order[e.ui] })) : null, aborted, nodes };
}

/* ---------- 1d. levels that need cutting ---------- */
function protrude(pieces, r) {
  const idx = shuffled(pieces.map((q, i) => i).filter(i => pieces[i].sol && !pieces[i].mod && pieces[i].cells.length <= 7), r);
  for (const i of idx) {
    const P = pieces[i];
    for (const dir of shuffled(['R', 'L', 'D', 'U'], r)) {
      let starts;
      if (dir === 'R') starts = P.cells.filter(c => c[0] === P.w - 1).map(([x, y]) => [x + 1, y]);
      else if (dir === 'L') starts = P.cells.filter(c => c[0] === 0).map(([x, y]) => [x - 1, y]);
      else if (dir === 'D') starts = P.cells.filter(c => c[1] === P.h - 1).map(([x, y]) => [x, y + 1]);
      else starts = P.cells.filter(c => c[1] === 0).map(([x, y]) => [x, y - 1]);
      const inHalf = ([x, y]) => dir === 'R' ? x >= P.w : dir === 'L' ? x < 0 : dir === 'D' ? y >= P.h : y < 0;
      for (let tr = 0; tr < 4; tr++) {
        const sz = r() < 0.28 ? 1 : r() < 0.62 ? 2 : 3;
        const st = starts[(r() * starts.length) | 0], X = [st], xs = new Set([st + '']);
        while (X.length < sz) {
          const cand = [];
          for (const [x, y] of X) for (const [dx, dy] of DIRS4) { const c = [x + dx, y + dy]; if (!inHalf(c) || xs.has(c + '')) continue; cand.push(c); }
          if (!cand.length) break;
          const c = cand[(r() * cand.length) | 0]; X.push(c); xs.add(c + '');
        }
        const nc = normCells(P.cells.concat(X));
        if (nc.w > MAX_EXTENT || nc.h > MAX_EXTENT) continue;
        const seam = dir === 'R' ? { axis: 'v', k: P.w - nc.x0 } : dir === 'L' ? { axis: 'v', k: -nc.x0 } : dir === 'D' ? { axis: 'h', k: P.h - nc.y0 } : { axis: 'h', k: -nc.y0 };
        const out = pieces.slice();
        const keepSide = dir === 'R' || dir === 'D' ? 0 : 1;
        out[i] = { cells: nc.cells, w: nc.w, h: nc.h, sol: null, mod: { type: 'extra', seam, keep: { [keepSide]: P.sol } } };
        return out;
      }
    }
  }
  return null;
}
function mergePair(pieces, r) {
  const idx = shuffled(pieces.map((q, i) => i).filter(i => pieces[i].sol && !pieces[i].mod), r);
  for (let a = 0; a < idx.length; a++) for (let b = a + 1; b < idx.length; b++) {
    const A = pieces[idx[a]], B = pieces[idx[b]];
    if (A.cells.length + B.cells.length > 10) continue;
    const ca = A.cells.map(([x, y]) => [x + A.sol.x, y + A.sol.y]), cb = B.cells.map(([x, y]) => [x + B.sol.x, y + B.sol.y]);
    const sa = new Set(ca.map(c => c + '')), sb = new Set(cb.map(c => c + ''));
    let seam = null, first = null, second = null;
    const mx = (cs, f) => f(...cs.map(c => c[0])), my = (cs, f) => f(...cs.map(c => c[1]));
    for (const [P, Q, qs, pp, qq] of [[ca, cb, sb, A, B], [cb, ca, sa, B, A]]) {
      if (mx(P, Math.max) + 1 === mx(Q, Math.min)) { const k = mx(Q, Math.min); if (P.some(([x, y]) => x === k - 1 && qs.has(k + ',' + y))) { seam = { axis: 'v', k }; first = pp; second = qq; break; } }
      if (my(P, Math.max) + 1 === my(Q, Math.min)) { const k = my(Q, Math.min); if (P.some(([x, y]) => y === k - 1 && qs.has(x + ',' + k))) { seam = { axis: 'h', k }; first = pp; second = qq; break; } }
    }
    if (!seam) continue;
    const nc = normCells(ca.concat(cb)); if (nc.w > MAX_EXTENT || nc.h > MAX_EXTENT) continue;
    const s2 = { axis: seam.axis, k: seam.k - (seam.axis === 'v' ? nc.x0 : nc.y0) };
    const out = pieces.filter((q, i) => i !== idx[a] && i !== idx[b]);
    out.push({ cells: nc.cells, w: nc.w, h: nc.h, sol: null, mod: { type: 'merge', seam: s2, keep: { 0: first.sol, 1: second.sol } } });
    return out;
  }
  return null;
}
function withCuts(base, need, r) {
  const n = base.n;
  for (let attempt = 0; attempt < 30; attempt++) {
    let pieces = base.pieces.map(q => ({ ...q })), ok = true;
    for (let c = 0; c < need; c++) {
      const next = (r() < 0.3 && mergePair(pieces, r)) || protrude(pieces, r);
      if (!next) { ok = false; break; }
      pieces = next;
    }
    if (!ok) continue;
    // the intended cuts always rebuild the base tiling, so only check that whole blocks alone cannot do it
    const units0 = pieces.map(q => solverUnit(q.cells, q.w, q.h, false));
    const r0 = solveTiling(n, null, units0, 0, 40000);
    if (r0.ok) continue;
    return { n, pieces, cuts: need };
  }
  return null;
}
function buildPuzzle(spec) {
  const toBase = puz => ({ n: puz.n, pieces: puz.pieces.map(q => ({ cells: q.cells, w: q.w, h: q.h, sol: q.sols[0] || null })) });
  const base = toBase(spec.src === 'data' ? dataPuzzle(spec) : generatePuzzle(spec));
  const need = spec.cuts || 0;
  if (!need) return { n: base.n, pieces: base.pieces, cuts: 0 };
  const r = rngFrom(spec.seed ^ 0x2c1b3c6d);
  let res = withCuts(base, need, r);
  for (let s = 1; !res && s < 8; s++) res = withCuts(toBase(generatePuzzle({ tier: spec.tier, seed: hash32(spec.seed + s * 7919) })), need, r);
  return res || { n: base.n, pieces: base.pieces, cuts: need };
}



function make(L){const z=buildPuzzle(levelSpec(L));return z.n+"x"+z.n+", "+z.pieces.length+" blocks, "+z.cuts+" cuts";}
function pack(L,seed){const z=buildPuzzle(levelSpec(L,seed));return [z.n,z.cuts,z.pieces.length,...z.pieces.map(q=>{const g=[...Array(q.h)].map(()=>Array(q.w).fill(0));for(const[x,y]of q.cells)g[y][x]=1;return g.map(r=>r.join("")).join("/")})].join(",");}
