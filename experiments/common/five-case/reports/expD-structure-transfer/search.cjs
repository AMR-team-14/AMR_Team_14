'use strict';

const L = require('../../lib.cjs');
const {chains, cycleThrough} = require('../../ils.cjs');
const {rng, clone} = require('../../search.cjs');
const {evaluateSeeds} = require('../../../../../simulator/score.cjs');

const flip = (dir, edges) => {
  const bits = dir.split('');
  for (const edge of edges) bits[edge] = bits[edge] === '0' ? '1' : '0';
  return bits.join('');
};

function mapTools(target) {
  const {p, csv} = L.caseInput(target);
  const fixed = L.parseDesign(csv).dir;
  const corridors = chains(p);
  const geometry = new Map();
  function direction(dir) {
    if (!geometry.has(dir)) {
      let g = null;
      if (/^[01]+$/.test(dir) && dir.length === p.edges.length &&
          (target !== 1 || dir === fixed) && (target !== 5 || dir[20] === dir[21])) {
        try { g = L.geometry(target, dir); } catch (error) {
          if (error.message !== 'Direction is not strongly connected') throw error;
        }
      }
      geometry.set(dir, g);
    }
    return geometry.get(dir);
  }
  function reversals(dir) {
    if (target === 1) return [];
    const bits = dir.split('').map(Number);
    const cycles = p.edges.map((_, index) => cycleThrough(p, bits, index)).filter(Boolean);
    return [...new Set([...corridors, ...cycles].map(edges => flip(dir, edges)))].filter(direction);
  }
  return {direction, reversals, corridors: corridors.length};
}

function initialPool(target, home, full, archive, profile) {
  const tools = mapTools(target);
  const p = L.caseInput(target).p;
  const historical = Object.values(archive.answers)
    .filter(row => row.case === target && Number.isFinite(row.s500?.cost) && row.s500.rejected === 0)
    .sort((a, b) => a.s500.cost - b.s500.cost || a.sha12.localeCompare(b.sha12))
    .map(row => L.parseDesign(row.text).dir);
  const known = [...new Set([home.dir, full.dir, ...historical])].filter(tools.direction);
  const take = profile.directions;
  const alternatives = target === 1 ? [] : [...new Set([
    ...tools.reversals(home.dir),
    ...(tools.corridors <= 10 ? L.directions(target).dirs : [])
  ])].filter(dir => tools.direction(dir) && !known.slice(0, take - 1).includes(dir))
    .sort((a, b) => tools.direction(a).sumFD - tools.direction(b).sumFD || a.localeCompare(b));
  const directions = target === 1 ? known : [...new Set([
    ...known.slice(0, take - 1), ...alternatives.slice(0, 1), ...known, ...alternatives
  ])].slice(0, take);
  const fleet = [...new Set(profile.fleetOffsets.map(offset => Math.max(p.nMin, Math.min(p.nMax, home.fleet + offset))))];
  if (!directions.length || !fleet.length) throw Error('Missing a direction or fleet start');
  return {directions, fleet};
}

function structure(target, design) {
  const canonical = L.candidate(target, design).design;
  return L.sha(JSON.stringify(canonical.nodes.map(({id, f, mx, lo, hi}) => [id, f, mx, lo, hi])));
}

function shuffle(array, random) {
  for (let i = array.length - 1; i > 0; i--) {
    const j = Math.floor(random() * (i + 1));
    [array[i], array[j]] = [array[j], array[i]];
  }
  return array;
}

const numeric = values => [...new Set(values.map(x => +x.toFixed(6)))].sort((a, b) => a - b);
function grid(node, geo) {
  if (node.f === 'urg') return [0.5];
  if (node.f === 'de' || node.f === 'dl') {
    const distances = geo[node.f];
    // A threshold at a distance and the interval up to the next distance give the same split.
    return [distances[0] - 0.001, ...distances];
  }
  if (node.f === 'qo') return Array.from({length: 23}, (_, i) => i - 1);
  const values = [0, 0.0002, 0.0005, 0.001, 0.002, 0.003, 0.005, 0.0075, 0.01, 0.015];
  for (let i = 4; i <= 20; i++) values.push(i * 0.005);
  for (let i = 5; i <= 20; i++) values.push(i * 0.025);
  for (let i = 3; i <= 24; i++) values.push(i * 0.25);
  return numeric([...values, 8, 12, 20, 30, node.th, node.th * 0.95, node.th * 1.05]);
}

function adapt(nodes, geo) {
  return nodes.map(node => {
    const values = grid(node, geo);
    const th = node.f === 'de' || node.f === 'dl' || node.f === 'qo'
      ? values.findLast(value => value <= node.th) ?? values[0] : node.th;
    return {...node, th};
  });
}

const compare = (a, b) => a.rejected - b.rejected || (a.cost ?? Infinity) - (b.cost ?? Infinity) ||
  a.sha.localeCompare(b.sha);

function search(target, text, expectedStructure, pool, profile, seeds, restart) {
  const tools = mapTools(target);
  const p = L.caseInput(target).p;
  const original = L.parseDesign(text);
  const random = rng(restart);
  const cache = new Map();
  const copy = design => ({...design, nodes: clone(design.nodes)});
  function score(candidate) {
    const result = L.candidate(target, candidate);
    if (structure(target, result.design) !== expectedStructure) throw Error('Tree structure changed');
    if (cache.has(result.sha)) return cache.get(result.sha);
    if (cache.size === profile.budget) return null;
    const evaluation = evaluateSeeds(target, result.text, seeds);
    const row = {sha: result.sha, text: result.text, design: result.design,
      cost: evaluation.pooled_cost, rejected: evaluation.rejected.length};
    cache.set(row.sha, row);
    return row;
  }

  const starts = [];
  for (const dir of pool.directions) {
    const nodes = adapt(original.nodes, tools.direction(dir));
    for (const fleet of pool.fleet) starts.push(score({dir, fleet, nodes}));
  }
  starts.sort(compare);
  let current = starts[0];
  let neighborhoods = 0;
  while (cache.size < profile.budget && neighborhoods < profile.budget * 3) {
    neighborhoods++;
    const design = current.design;
    const geo = tools.direction(design.dir);
    const thresholds = [];
    for (const node of design.nodes) {
      for (const th of grid(node, geo)) {
        if (th === node.th) continue;
        const changed = copy(design);
        changed.nodes.find(other => other.id === node.id).th = th;
        thresholds.push(changed);
      }
    }
    const vehicleMoves = [-1, 1].map(delta => design.fleet + delta)
      .filter(fleet => fleet >= p.nMin && fleet <= p.nMax)
      .map(fleet => ({...design, fleet}));
    const directionMoves = tools.reversals(design.dir)
      .map(dir => ({...design, dir, nodes: adapt(design.nodes, tools.direction(dir))}));
    const moves = [...shuffle([...vehicleMoves, ...directionMoves], random).slice(0, 4),
      ...shuffle(thresholds, random).slice(0, 14)];
    let better;
    for (const move of moves) {
      const row = score(move);
      if (!row) break;
      if (row.rejected < current.rejected || (row.cost !== null && row.cost < (current.cost ?? Infinity) - 0.00005)) {
        better = row;
        break;
      }
    }
    if (better) { current = better; continue; }
    // Restart from a shared screened start and perturb one or two dimensions.
    const base = starts[Math.floor(random() * Math.min(starts.length, 5))].design;
    const kick = copy(base);
    const directions = tools.reversals(kick.dir);
    if (directions.length) kick.dir = directions[Math.floor(random() * directions.length)];
    if (random() < 0.5) kick.fleet = pool.fleet[Math.floor(random() * pool.fleet.length)];
    const geometry = tools.direction(kick.dir);
    kick.nodes = adapt(kick.nodes, geometry);
    const mutable = kick.nodes.filter(node => node.f !== 'urg');
    if (mutable.length) {
      const node = mutable[Math.floor(random() * mutable.length)];
      const values = grid(node, geometry);
      node.th = values[Math.floor(random() * values.length)];
    }
    current = score(kick) || current;
  }
  if (cache.size !== profile.budget) throw Error(`Only ${cache.size} distinct evaluations for budget ${profile.budget}`);
  const stable = [...cache.values()].filter(row => row.cost !== null).sort(compare);
  if (!stable.length) throw Error('No stable training candidate');
  return {restart, trials: cache.size,
    rejectedTrials: [...cache.values()].filter(row => row.rejected > 0).length,
    shortlist: stable.slice(0, profile.shortlist).map(({design, ...row}) => row)};
}

module.exports = {evaluateSeeds, initialPool, mapTools, search, structure};
