'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { Worker } = require('node:worker_threads');

const simDir = path.resolve(__dirname, '../../simulator');
const inputs = require(path.join(simDir, 'internal/inputs.json'));

class SimPool {
  constructor(numWorkers = 10) {
    this.workers = [];
    this.nextId = 1;
    this.pending = new Map();
    const workerPath = path.join(__dirname, 'worker_sim.cjs');
    for (let i = 0; i < numWorkers; i++) {
      const w = new Worker(workerPath, { workerData: { simDir } });
      w.on('message', (msg) => {
        const cb = this.pending.get(msg.id);
        if (cb) {
          this.pending.delete(msg.id);
          cb(msg);
        }
      });
      this.workers.push(w);
    }
  }

  runChunk(workerIdx, caseIdx, csv, seeds) {
    return new Promise((resolve) => {
      const id = this.nextId++;
      this.pending.set(id, resolve);
      this.workers[workerIdx].postMessage({ id, caseIdx, csv, seeds });
    });
  }

  async evaluate(caseIdx, csv, seeds) {
    const input = inputs[caseIdx - 1];
    const p = input.p;
    const rows = csv.trim().split(/\r?\n/);
    const n = Number(rows[1].split(',')[1]);
    const bits = rows[0].split(',')[1];
    if (!/^dir,[01]+$/.test(rows[0]) || bits.length !== p.edges.length || !/^fleet,\d+$/.test(rows[1]) || n < 1) {
      return { case: caseIdx, fleet: n, seeds: seeds.length, pooled_cost: null, error: 'invalid_header', rejected: seeds };
    }
    const k = this.workers.length;
    const chunks = Array.from({ length: k }, () => []);
    seeds.forEach((s, idx) => chunks[idx % k].push(s));

    const tasks = [];
    for (let i = 0; i < k; i++) {
      if (chunks[i].length > 0) tasks.push(this.runChunk(i, caseIdx, csv, chunks[i]));
    }
    const results = await Promise.all(tasks);
    let wSum = 0;
    let wCount = 0;
    const wu = [];
    const rejected = [];
    for (const r of results) {
      if (!r.ok) {
        return { case: caseIdx, fleet: n, seeds: seeds.length, pooled_cost: null, error: r.error, rejected: seeds };
      }
      wSum += r.wSum;
      wCount += r.wCount;
      for (const v of r.wu) wu.push(v);
      for (const s of r.rejected) rejected.push(s);
    }
    rejected.sort((a, b) => a - b);
    if (rejected.length > 0) {
      return { case: caseIdx, fleet: n, seeds: seeds.length, pooled_cost: null, rejected_count: rejected.length, rejected };
    }
    wu.sort((a, b) => a - b);
    const rate = p.alpha * p.flows.reduce((s, f) => s + f[2], 0);
    const fleetCost = p.cAGV * n;
    const waitCost = p.cW * rate * (wSum / wCount);
    const u95 = wu[Math.floor(0.95 * (wu.length - 1))];
    const urgCost = p.cU * u95;
    const cost = fleetCost + waitCost + urgCost;
    return {
      case: caseIdx,
      fleet: n,
      seeds: seeds.length,
      pooled_cost: Number(cost.toFixed(4)),
      fleet_cost: Number(fleetCost.toFixed(4)),
      waiting_cost: Number(waitCost.toFixed(4)),
      urgent_cost: Number(urgCost.toFixed(4)),
      urgent_p95: Number(u95.toFixed(4)),
      rejected_count: 0,
      rejected: []
    };
  }

  close() {
    for (const w of this.workers) w.terminate();
  }
}

function parseCsv(csvText) {
  const lines = csvText.trim().split(/\r?\n/);
  const dir = lines[0].split(',')[1].trim();
  const fleet = Number(lines[1].split(',')[1].trim());
  const nodes = lines.slice(2).map((line) => {
    const parts = line.split(',');
    return {
      id: Number(parts[1]),
      f: parts[2].trim(),
      op: parts[3].trim(),
      th: Number(parts[4]),
      lo: Number(parts[5]),
      hi: Number(parts[6])
    };
  });
  return { dir, fleet, nodes };
}

function formatCsv(spec) {
  const header = [`dir,${spec.dir}`, `fleet,${spec.fleet}`];
  const body = spec.nodes.map((n) => `key,${n.id},${n.f},${n.op},${n.th},${n.lo},${n.hi}`);
  return [...header, ...body].join('\n') + '\n';
}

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

function buildDist(entries) {
  const rows = entries.filter(([, w]) => w > 0).sort((a, b) => a[0] - b[0]);
  const total = rows.reduce((s, [, w]) => s + w, 0);
  let cum = 0;
  const cdf = rows.map(([d, w]) => [d, (cum += w) / total]);
  const weighted = rows.reduce((s, [d, w]) => s + d * w, 0) / total;
  return { weighted, cdf, min: rows[0][0], max: rows[rows.length - 1][0] };
}

function cdfAt(dist, th) {
  let q = 0;
  for (const [d, c] of dist.cdf) {
    if (d <= th) q = c;
    else break;
  }
  return q;
}

function quantileVal(dist, q) {
  if (q <= 0) return Math.max(0, dist.min - 0.1);
  if (q >= 1) return dist.max;
  for (const [d, c] of dist.cdf) {
    if (c >= q) return d;
  }
  return dist.max;
}

function extractPhysics(caseIdx, dirStr) {
  const p = inputs[caseIdx - 1].p;
  const bits = dirStr.split('').map(Number);
  const { D, NX, deg, sccOk } = computeNetwork(p, bits);
  if (!sccOk) throw Error(`C${caseIdx} direction is not strongly connected`);

  let totalW = 0;
  let urgW = 0;
  const starts = Array(p.pd.length).fill(0);
  const ends = Array(p.pd.length).fill(0);
  const urgStarts = Array(p.pd.length).fill(0);
  const dlEntries = [];
  let sumCrossL = 0;

  for (const [o, r, w] of p.flows) {
    const isUrg = r === p.urgentDest ? 1 : 0;
    totalW += w;
    urgW += w * isUrg;
    starts[o] += w;
    ends[r] += w;
    urgStarts[o] += w * isUrg;
    const d = D[p.pd[o]][p.pd[r]];
    dlEntries.push([d, w]);
    sumCrossL += w * countPathJunctions(NX, deg, p.pd[o], p.pd[r]);
  }

  const deEntries = [];
  const deUrgEntries = [];
  let sumCrossE = 0;
  let totalPairW = 0;
  for (let r = 0; r < p.pd.length; r++) {
    for (let o = 0; o < p.pd.length; o++) {
      const pw = ends[r] * starts[o];
      if (pw <= 0) continue;
      const d = D[p.pd[r]][p.pd[o]];
      deEntries.push([d, pw]);
      if (urgStarts[o] > 0) deUrgEntries.push([d, ends[r] * urgStarts[o]]);
      sumCrossE += pw * countPathJunctions(NX, deg, p.pd[r], p.pd[o]);
      totalPairW += pw;
    }
  }

  const dl = buildDist(dlEntries);
  const de = buildDist(deEntries);
  const deUrg = deUrgEntries.length > 0 ? buildDist(deUrgEntries) : de;
  const avgCrossL = sumCrossL / totalW;
  const avgCrossE = sumCrossE / totalPairW;
  const ratePerMin = (p.alpha * totalW) / 60;
  const fac = 60 / p.at;
  const tBasic = fac * (de.weighted / p.ve + dl.weighted / p.vc + p.tl + p.tu);
  const tEff = tBasic + fac * p.p * (avgCrossE + avgCrossL);
  const busyBasic = ratePerMin * tBasic;
  const busyEff = ratePerMin * tEff;
  const uRatio = urgW / totalW;
  const locations = starts.filter((x) => x > 0).length;

  return {
    caseIdx,
    p,
    dl,
    de,
    deUrg,
    avgCrossL,
    avgCrossE,
    ratePerMin,
    tBasic,
    tEff,
    busyBasic,
    busyEff,
    uRatio,
    locations
  };
}

function estimatePhysicsFleet(srcPhys, srcFleet, tgtPhys) {
  // Effective Little's law busy fleet + slack scaled by sqrt(busyEff) and effective cycle time
  // Calibrated strictly from source slack ratio so it is zero-shot w.r.t. target!
  const srcSlack = Math.max(1, srcFleet - srcPhys.busyEff);
  const srcK = srcSlack / Math.sqrt(srcPhys.busyEff * srcPhys.tEff);
  const est = tgtPhys.busyEff + srcK * Math.sqrt(tgtPhys.busyEff * tgtPhys.tEff);
  return Math.max(Math.ceil(tgtPhys.busyEff + 1), Math.min(tgtPhys.p.nMax, Math.round(est)));
}

function transferTree(srcSpec, srcPhys, tgtPhys, mode) {
  const round = (x) => Number(x.toFixed(5));
  const nodes = srcSpec.nodes.map((node) => {
    const out = { ...node };
    if (node.f === 'urg') {
      out.th = 0.5;
      return out;
    }
    if (mode === 'raw') {
      return out;
    }
    if (mode === 'stat_norm') {
      if (node.f === 'de') out.th = round(node.th * (tgtPhys.de.weighted / srcPhys.de.weighted));
      else if (node.f === 'dl') out.th = round(node.th * (tgtPhys.dl.weighted / srcPhys.dl.weighted));
      else if (node.f === 'w') out.th = round(node.th * (tgtPhys.tBasic / srcPhys.tBasic));
      else if (node.f === 'qo') out.th = Math.max(1, Math.round(node.th));
      return out;
    }
    if (mode === 'physics_norm') {
      if (node.f === 'dl') {
        // Quantile mapping on flow-weighted loaded distance CDF
        const q = cdfAt(srcPhys.dl, node.th);
        out.th = round(quantileVal(tgtPhys.dl, q));
      } else if (node.f === 'de') {
        // Empty travel distance scaled by deUrg/de ratio AND urgent-ratio hoarding adjustment
        const distRatio = tgtPhys.de.weighted / srcPhys.de.weighted;
        const urgRatioAdj = Math.max(0.55, Math.min(1.45, Math.pow(srcPhys.uRatio / Math.max(0.01, tgtPhys.uRatio), 0.25)));
        out.th = round(node.th * distRatio * urgRatioAdj);
      } else if (node.f === 'w') {
        // Effective cycle time (including 0.36m junction crossings!) scaling
        if (node.th <= 0.005) {
          out.th = node.th; // Keep dual-regime arrival trigger crisp
        } else {
          out.th = round(node.th * (tgtPhys.tEff / srcPhys.tEff));
        }
      } else if (node.f === 'qo') {
        const loadSrc = (srcPhys.ratePerMin * srcPhys.tEff) / srcPhys.locations;
        const loadTgt = (tgtPhys.ratePerMin * tgtPhys.tEff) / tgtPhys.locations;
        out.th = Math.max(1, Math.round(node.th * (loadTgt / loadSrc)));
      }
      return out;
    }
    throw Error(`Unknown mode: ${mode}`);
  });
  return nodes;
}

module.exports = {
  SimPool,
  inputs,
  parseCsv,
  formatCsv,
  extractPhysics,
  estimatePhysicsFleet,
  transferTree
};
