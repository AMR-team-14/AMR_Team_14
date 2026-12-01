'use strict';

const fs = require('node:fs');
const path = require('node:path');

const simDir = path.resolve(__dirname, '../../simulator');
const inputs = require(path.join(simDir, 'internal/inputs.json'));

function computeNetwork(p, bits) {
  const n = p.nodes.length;
  const D = Array.from({ length: n }, (_, i) => Array.from({ length: n }, (_, j) => (i === j ? 0 : Infinity)));
  const NX = Array.from({ length: n }, (_, i) => Array.from({ length: n }, (_, j) => (i === j ? i : -1)));
  const deg = Array(n).fill(0);
  p.edges.forEach(([u, v, d], k) => {
    deg[u]++;
    deg[v]++;
    if (bits[k]) [u, v] = [v, u];
    D[u][v] = d;
    NX[u][v] = v;
  });
  for (let k = 0; k < n; k++) {
    for (let i = 0; i < n; i++) {
      for (let j = 0; j < n; j++) {
        const d = D[i][k] + D[k][j];
        if (d < D[i][j]) {
          D[i][j] = d;
          NX[i][j] = NX[i][k];
        }
      }
    }
  }
  const sccOk = !D.some((row) => row.includes(Infinity));
  return { D, NX, deg, sccOk };
}

function countPathJunctions(NX, deg, u, v) {
  if (u === v || NX[u][v] < 0) return 0;
  let cur = u;
  let cnt = 0;
  let guard = 0;
  while (cur !== v && guard++ < 200) {
    cur = NX[cur][v];
    if (cur < 0) return Infinity;
    if (deg[cur] >= 3) cnt++;
  }
  return cnt;
}

for (let c = 1; c <= 5; c++) {
  const input = inputs[c - 1];
  const p = input.p;
  const csvPath = path.resolve(__dirname, `../case${c}/KMJ-1127-V3-C${c}/answer.csv`);
  const rows = fs.readFileSync(csvPath, 'utf8').trim().split(/\r?\n/);
  const bits = rows[0].split(',')[1].split('').map(Number);
  const fleet = Number(rows[1].split(',')[1]);

  const { D, NX, deg, sccOk } = computeNetwork(p, bits);
  const junctions = deg.filter((d) => d >= 3).length;

  let totalWeight = 0;
  let urgentWeight = 0;
  const starts = Array(p.pd.length).fill(0);
  const ends = Array(p.pd.length).fill(0);
  const urgStarts = Array(p.pd.length).fill(0);

  let sumDl = 0;
  let sumCrossL = 0;
  for (const flow of p.flows) {
    const [o, r, w, uFlag] = flow;
    const uProb = uFlag !== undefined ? uFlag : 0;
    totalWeight += w;
    urgentWeight += w * uProb;
    starts[o] += w;
    ends[r] += w;
    urgStarts[o] += w * uProb;
    const uNode = p.pd[o];
    const vNode = p.pd[r];
    sumDl += w * D[uNode][vNode];
    sumCrossL += w * countPathJunctions(NX, deg, uNode, vNode);
  }

  let sumDe = 0;
  let sumCrossE = 0;
  let sumDeUrg = 0;
  let totalPairW = 0;
  let totalUrgPairW = 0;
  for (let r = 0; r < p.pd.length; r++) {
    for (let o = 0; o < p.pd.length; o++) {
      const pw = ends[r] * starts[o];
      const upw = ends[r] * urgStarts[o];
      const d = D[p.pd[r]][p.pd[o]];
      const cr = countPathJunctions(NX, deg, p.pd[r], p.pd[o]);
      sumDe += pw * d;
      sumCrossE += pw * cr;
      totalPairW += pw;
      sumDeUrg += upw * d;
      totalUrgPairW += upw;
    }
  }

  const avgDl = sumDl / totalWeight;
  const avgCrossL = sumCrossL / totalWeight;
  const avgDe = sumDe / totalPairW;
  const avgCrossE = sumCrossE / totalPairW;
  const avgDeUrg = totalUrgPairW > 0 ? sumDeUrg / totalUrgPairW : avgDe;

  const ratePerHour = p.alpha * totalWeight;
  const ratePerMin = ratePerHour / 60;
  const fac = 60 / p.at;
  const tBasic = fac * (avgDe / p.ve + avgDl / p.vc + p.tl + p.tu);
  const tEff = tBasic + fac * p.p * (avgCrossE + avgCrossL);

  const busyBasic = ratePerMin * tBasic;
  const busyEff = ratePerMin * tEff;

  console.log(JSON.stringify({
    case: c,
    sccOk,
    fleet_v3: fleet,
    nodes: p.nodes.length,
    edges: p.edges.length,
    junctions,
    rate_hr: +ratePerHour.toFixed(2),
    u_ratio: +(p.pu ?? (urgentWeight / totalWeight)).toFixed(4),
    avgDl: +avgDl.toFixed(2),
    avgDe: +avgDe.toFixed(2),
    avgDeUrg: +avgDeUrg.toFixed(2),
    avgCrossE: +avgCrossE.toFixed(2),
    avgCrossL: +avgCrossL.toFixed(2),
    tBasic_min: +tBasic.toFixed(3),
    tEff_min: +tEff.toFixed(3),
    busyBasic: +busyBasic.toFixed(2),
    busyEff: +busyEff.toFixed(2),
    slack_v3: +(fleet - busyEff).toFixed(2),
    util_v3: +(busyEff / fleet).toFixed(3)
  }));
}
