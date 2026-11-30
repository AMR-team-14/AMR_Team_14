'use strict';

const L = require('../../lib.cjs');
const {mapTools} = require('./search.cjs');

const modes = {
  de: ['weighted', 'mean', 'median', 'quantile'],
  dl: ['weighted', 'mean', 'median', 'quantile'],
  w: ['service', 'arrival', 'fixed'],
  qo: ['integer', 'load']
};
const initial = {de: 'weighted', dl: 'weighted', w: 'service', qo: 'integer'};
const percentile = (dist, q) => q <= 0 ? dist[0][0] - 0.001 :
  dist.find(([, cumulative]) => cumulative >= q)?.[0] ?? dist.at(-1)[0];
const round = x => +x.toFixed(6);

function distribution(entries) {
  const rows = entries.filter(([, weight]) => weight > 0).sort((a, b) => a[0] - b[0]);
  const total = rows.reduce((sum, [, weight]) => sum + weight, 0);
  if (total <= 0) throw Error('Empty demand distribution');
  let cumulative = 0;
  return {
    weighted: rows.reduce((sum, [distance, weight]) => sum + distance * weight, 0) / total,
    mean: rows.reduce((sum, [distance]) => sum + distance, 0) / rows.length,
    cdf: rows.map(([distance, weight]) => [distance, (cumulative += weight) / total])
  };
}

function environment(c) {
  const p = L.caseInput(c).p;
  const starts = Array(p.pd.length).fill(0);
  const ends = Array(p.pd.length).fill(0);
  for (const [from, to, weight] of p.flows) {
    starts[from] += weight;
    ends[to] += weight;
  }
  const rate = p.alpha * starts.reduce((sum, x) => sum + x, 0) / 60;
  const locations = starts.filter(x => x > 0).length;
  const tools = mapTools(c);
  const cache = new Map();
  function scales(dir) {
    if (cache.has(dir)) return cache.get(dir);
    if (!tools.direction(dir)) throw Error('Invalid direction for C' + c);
    const {D} = L.network(p, dir.split('').map(Number));
    const de = distribution(p.pd.flatMap((from, r) =>
      p.pd.map((to, o) => [D[from][to], ends[r] * starts[o]])));
    const dl = distribution(p.flows.map(([o, r, weight]) => [D[p.pd[o]][p.pd[r]], weight]));
    const factor = 60 / p.at;
    const service = factor * (de.weighted / p.ve + dl.weighted / p.vc + p.tl + p.tu);
    const values = {de, dl, w: {service, arrival: 1 / rate, fixed: 1},
      qo: {integer: 1, load: Math.max(1, rate * service / locations)}};
    cache.set(dir, values);
    return values;
  }
  return {...tools, p, scales};
}

function setThreshold(field, mode, coefficient, scales) {
  if (field === 'urg') return 0.5;
  if (mode === 'absolute') return round(coefficient);
  const scale = scales[field];
  if (mode === 'quantile') return round(percentile(scale.cdf, coefficient));
  const base = mode === 'median' ? percentile(scale.cdf, 0.5) : scale[mode];
  if (!(base > 0)) throw Error('Invalid scale for ' + field + '/' + mode);
  const threshold = coefficient * base;
  return field === 'qo' ? Math.round(threshold) : round(threshold);
}

function coefficient(field, mode, threshold, scales) {
  if (field === 'urg') return 0.5;
  if (mode === 'absolute') return threshold;
  const scale = scales[field];
  if (mode === 'quantile') return scale.cdf.findLast(([d]) => d <= threshold)?.[1] ?? 0;
  const base = mode === 'median' ? percentile(scale.cdf, 0.5) : scale[mode];
  return threshold / base;
}

function materialize(tree, model, env, setup) {
  const scales = env.scales(setup.dir);
  return {...setup, nodes: tree.map(node => ({...node,
    th: setThreshold(node.f, model.modes[node.f], model.coefficients[node.id], scales)
  }))};
}

module.exports = {modes, initial, environment, coefficient, materialize};
