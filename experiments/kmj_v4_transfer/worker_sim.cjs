'use strict';

const { parentPort, workerData } = require('node:worker_threads');
const fs = require('node:fs');
const path = require('node:path');

const simDir = workerData.simDir;
const inputs = require(path.join(simDir, 'internal/inputs.json'));
const simulation = fs.readFileSync(path.join(simDir, 'internal/jsim.cjs'), 'utf8');

function network(p, bits) {
  const n = p.nodes.length;
  const D = Array.from({ length: n }, (_, i) => Array.from({ length: n }, (_, j) => (i === j ? 0 : Infinity)));
  const NX = Array.from({ length: n }, (_, i) => Array.from({ length: n }, (_, j) => (i === j ? i : -1)));
  p.edges.forEach(([u, v, d], k) => {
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
  if (D.some((row) => row.includes(Infinity))) throw Error('Disconnected');
  return { D, NX };
}

function engine(p, bits) {
  const mod = { exports: {} };
  const resolve = (name) => {
    if (name === './web/engine_raw.js') return { DATA_AGV: { ...p, fixedDir: bits }, agvNet_: network };
    if (name === 'worker_threads') return { isMainThread: true };
    throw Error(name);
  };
  Function('require', 'module', simulation)(resolve, mod);
  return mod.exports;
}

parentPort.on('message', (task) => {
  const { id, caseIdx, csv, seeds } = task;
  try {
    const input = inputs[caseIdx - 1];
    const rows = csv.trim().split(/\r?\n/);
    const n = Number(rows[1].split(',')[1]);
    const bits = rows[0].split(',')[1];
    const sim = engine(input.p, bits);
    const ds = sim.parseSpec(n, rows.slice(2).map((s) => s.slice(4)).join(';'));
    const ws = [];
    const wu = [];
    const rejected = [];
    for (const currentSeed of seeds) {
      if (sim.simulate(ds, currentSeed, 0, ws, wu).unstable) {
        rejected.push(currentSeed);
      }
    }
    const wSum = ws.reduce((s, v) => s + v, 0);
    parentPort.postMessage({ id, ok: true, wSum, wCount: ws.length, wu, rejected });
  } catch (err) {
    parentPort.postMessage({ id, ok: false, error: err.message });
  }
});
