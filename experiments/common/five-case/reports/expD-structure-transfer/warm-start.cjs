'use strict';

const L = require('../../lib.cjs');
const {rng} = require('../../search.cjs');

const clip = (value, min, max) => Math.max(min, Math.min(max, value));
const uniq = values => [...new Set(values)];
const serialized = value => Number(value.toFixed(6));
const pick = (items, next) => items[Math.floor(next() * items.length)];
const widths = [0.05, 0.15, 0.3, 0.6];
const nearbyTimes = [0, 0.0002, 0.001, 0.003, 0.01, 0.02, 0.025, 0.03, 0.04, 0.05, 0.075, 0.10, 0.3, 1, 3, 6];

function cutoffs(distances) {
  const bins = uniq(distances.map(distance => {
    const boundary = Math.ceil(distance * 1e6) / 1e6;
    return serialized(boundary < distance ? boundary + 0.000001 : boundary);
  }));
  return [serialized(Math.floor(distances[0] * 1e6) / 1e6 - 0.000001), ...bins];
}

function project(values, theta) {
  return values[Math.max(0, values.findLastIndex(x => x <= serialized(theta)))];
}

function mapStats(env) {
  const p = env.p;
  const degree = Array(p.nodes.length).fill(0);
  for (const [a, b] of p.edges) { degree[a]++; degree[b]++; }
  const from = Array(p.pd.length).fill(0);
  const to = Array(p.pd.length).fill(0);
  for (const [o, d, f] of p.flows) { from[o] += f; to[d] += f; }
  const flow = from.reduce((a, b) => a + b, 0);
  const rate = p.alpha * flow / 60;
  const perMinute = 60 / p.at;
  const byDir = new Map();
  return dir => {
    if (byDir.has(dir)) return byDir.get(dir);
    const geo = env.direction(dir);
    if (!geo) throw Error('Invalid warm-start direction');
    const {NX} = L.network(p, dir.split('').map(Number));
    const crossings = (start, end) => {
      let n = 0;
      for (let at = start; at !== end;) {
        at = NX[at][end];
        if (at !== end && degree[at] >= 3) n++;
      }
      return n;
    };
    const perTrip = p.pd.map(a => p.pd.map(b => crossings(a, b)));
    const empty = to.reduce((sum, weight, r) => sum + from.reduce(
      (subtotal, trips, o) => subtotal + weight * trips * perTrip[r][o] / (flow * flow), 0), 0);
    const loaded = p.flows.reduce((sum, [o, d, f]) => sum + f * perTrip[o][d] / flow, 0);
    const scales = env.scales(dir);
    const cycle = scales.w.service + p.p * perMinute * (empty + loaded);
    const stats = {de: cutoffs(geo.de), dl: cutoffs(geo.dl), scales, cycle, rate,
      inferredFleet: clip(Math.round(rate * cycle), p.nMin, p.nMax)};
    byDir.set(dir, stats);
    return stats;
  };
}

function canonicalNode(node, stats) {
  const {f, th} = node;
  const value = f === 'de' || f === 'dl' ? project(stats[f], th)
    : f === 'qo' ? Math.max(-1, Math.floor(th)) : serialized(th);
  return {...node, th: value};
}

function initialize(tree, sourceStats, targetStats, timing) {
  return tree.map(node => {
    let th = node.th;
    const {f} = node;
    if (timing !== 'raw' && f !== 'urg') {
      const scale = f === 'w' ? timing : f === 'qo' ? 'load' : 'weighted';
      th *= targetStats.scales[f][scale] / sourceStats.scales[f][scale];
      if (f === 'qo') th = Math.round(th);
    }
    return canonicalNode({...node, th}, targetStats);
  });
}

function startingPoints({source, map, target, stats, env, family}) {
  const original = stats[source.origin - 1](source.design.dir);
  const relevant = [map.home.dir, ...map.pool.directions].slice(0, 4);
  const directions = uniq(target === source.origin ? [map.home.dir, source.design.dir, ...relevant] : relevant);
  const p = env.p;
  return directions.flatMap((dir, i) => {
    const targetStats = stats[target - 1](dir);
    return [map.home.fleet, targetStats.inferredFleet, map.home.fleet - 1, targetStats.inferredFleet + 1]
      .map((fleet, j) => {
        const timing = family === 'raw_start' ? 'raw' : (i + (j > 1 ? 1 : 0)) % 2 === 0 ? 'service' : 'arrival';
        return {kind: j % 2 === 0 ? 'historical_fleet' : 'cycle_fleet', timing,
          fleetEstimate: targetStats.inferredFleet, cycleMinutes: targetStats.cycle, arrivalRate: targetStats.rate,
          design: {dir, fleet: clip(fleet, p.nMin, p.nMax),
            nodes: initialize(source.design.nodes, original, targetStats, timing)}};
      });
  });
}

// Alternate coordinate moves and periodically pick another strong start. All changes after
// initialization act on native case values. Shared coefficients never constrain the result.
function nextDesign(base, env, map, stats, next, i) {
  const out = {dir: base.dir, fleet: base.fleet, nodes: base.nodes.map(n => ({...n}))};
  const editable = out.nodes.filter(n => n.f !== 'urg');
  if (i % 5 === 0) {
    const dirs = uniq([...map.pool.directions, ...env.reversals(out.dir)]).filter(dir => dir !== out.dir);
    if (dirs.length) out.dir = pick(dirs, next);
  } else if (i % 5 === 1 || !editable.length) {
    out.fleet = clip(out.fleet + pick([-2, -1, 1, 2], next), env.p.nMin, env.p.nMax);
  } else {
    const node = pick(editable, next);
    const {f, th} = node;
    if (f === 'de' || f === 'dl') {
      const bins = stats(out.dir)[f];
      const index = bins.findLastIndex(x => x <= th);
      node.th = bins[clip(index + pick([-3, -1, 1, 3], next), 0, bins.length - 1)];
    } else if (f === 'qo') {
      node.th = Math.max(-1, th + pick([-2, -1, 1, 2], next));
    } else {
      const ticks = nearbyTimes.slice().sort((a, b) => Math.abs(a - th) - Math.abs(b - th)).filter(x => x !== th);
      node.th = next() < 0.4 ? pick(ticks.slice(0, 4), next)
        : Math.max(0, (th || 0.0002) * (1 + pick(widths, next) * (next() < 0.5 ? -1 : 1)));
    }
  }
  out.nodes = out.nodes.map(n => canonicalNode(n, stats(out.dir)));
  return out;
}

const compare = (a, b) => a.rejected - b.rejected || (a.cost ?? Infinity) - (b.cost ?? Infinity);
function tune({source, map, env, stats, target, family, budget, local, salt, carried = []}) {
  const next = rng(salt + source.origin * 111 + target * 37 + Number(source.id.split('-')[1]));
  const seen = new Set();
  const rows = [];
  const starts = [];
  const score = (design, provenance) => {
    if (rows.length >= budget) return;
    const key = L.designText(design);
    if (seen.has(key)) return;
    seen.add(key);
    const result = {design, ...local(target, design)};
    rows.push(result);
    rows.sort(compare);
    if (provenance) starts.push({...provenance, ...result});
  };
  const initial = startingPoints({source, map, target, stats, env, family});
  for (const seed of carried.slice(0, 2)) score(seed, {kind: 'screen'});
  for (const {design, ...rest} of initial) {
    score(design, rest);
    if (rows.length >= Math.max(3, Math.floor(budget * 0.4))) break;
  }
  for (let i = 0; rows.length < budget && i < budget * 18; i++) {
    const parent = i % 6 < 4 ? rows[0] : pick(i % 6 === 5 ? rows : rows.slice(0, 4), next);
    score(nextDesign(parent.design, env, map, stats[target - 1], next, i));
  }
  if (!rows.length) throw Error('No warm-start candidates in C' + target);
  return {trials: rows.length, starts, top: rows.slice(0, 2)};
}

module.exports = {mapStats, tune, cutoffs, project};
