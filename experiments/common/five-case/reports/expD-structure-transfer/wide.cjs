'use strict';

const fs = require('node:fs');
const path = require('node:path');
const L = require('../../lib.cjs');
const {rng} = require('../../search.cjs');
const {evaluateSeeds, initialPool, search, structure} = require('./search.cjs');
const N = require('./normalize.cjs');
const W = require('./warm-start.cjs');

const here = __dirname;
const root = path.resolve(here, '../../../../..');
const cases = [1, 2, 3, 4, 5];
const sharedFamilies = ['absolute', 'normalized'];
const warmFamilies = ['raw_start', 'scaled_start'];
const familiesFor = manifest => manifest.profile.warm ? warmFamilies : sharedFamilies;
const resultFamilies = manifest => manifest.profile.warm ? [...warmFamilies, 'best_start'] : sharedFamilies;
const range = (first, last) => Array.from({length: last - first + 1}, (_, i) => first + i);
const profiles = {
  pilot: {screen: [26], polish: [31, 32], select: range(151, 155), holdout: range(351, 355),
    screenBudget: 8, polishBudget: 12, finalists: 1, directions: 3, fleetOffsets: [-2, 0, 3], localBudget: 10},
  full: {screen: range(26, 29), polish: range(31, 38), select: range(151, 200), holdout: range(3000001, 3000500),
    screenBudget: 12, polishBudget: 28, finalists: 2, directions: 6, fleetOffsets: [-4, -2, 0, 3, 8], localBudget: 36},
  'warm-pilot': {warm: true, screen: [41], polish: [46, 47], select: range(211, 215), holdout: range(401, 405),
    screenBudget: 6, polishBudget: 9, finalists: 1, directions: 3, fleetOffsets: [-2, 0, 3]},
  'warm-full': {warm: true, screen: range(41, 44), polish: range(46, 53), select: range(211, 260),
    holdout: range(4000001, 4000500), screenBudget: 12, polishBudget: 28, finalists: 2,
    directions: 6, fleetOffsets: [-4, -2, 0, 3, 8]}
};
const beta = 0.5;
const read = file => fs.readFileSync(file, 'utf8');
const readJson = file => JSON.parse(read(file));
const data = x => JSON.stringify(x, null, 2) + '\n';
const digest = x => L.sha(data(x));
const write = (file, value) => fs.writeFileSync(file, value, {flag: 'wx'});
const frozenPath = 'frozen.json';
const scorePath = 'experiments/common/five-case/team/scores.json';
const baselinePath = c => `best/case${c}-robust.csv`;
const code = [
  __filename, path.join(here, 'normalize.cjs'), path.join(here, 'search.cjs'),
  path.join(root, 'simulator/score.cjs'), path.join(root, 'simulator/internal/jsim.cjs'),
  path.join(root, 'simulator/internal/inputs.json'), path.join(here, '../../lib.cjs'),
  path.join(here, '../../inputs.json'), path.join(here, '../../ils.cjs'), path.join(here, '../../search.cjs')
];
const codeDigest = profile => {
  const paths = profile.warm ? [...code, path.join(here, 'warm-start.cjs')] : code;
  return digest(paths.map(file => [path.relative(root, file), L.sha(read(file))]));
};
const envs = cases.map(N.environment);
const warmStats = envs.map(W.mapStats);
const at = (rows, c) => rows[c - 1];
const setup = ({dir, fleet}) => ({dir, fleet});

function selectStructures(archive, c) {
  const ranked = Object.values(archive.answers).filter(row =>
    row.case === c && row.s500?.rejected === 0 && Number.isFinite(row.s500.cost)
  ).sort((a, b) => a.s500.cost - b.s500.cost || a.sha12.localeCompare(b.sha12));
  const distinct = new Set();
  const selected = [];
  for (const [index, row] of ranked.entries()) {
    const design = L.parseDesign(row.text);
    if (!at(envs, c).direction(design.dir)) continue;
    const id = structure(c, design);
    if (distinct.has(id)) continue;
    distinct.add(id);
    selected.push({id: `c${c}-${selected.length + 1}`, origin: c, structure: id, answer: row.sha12,
      historicalRank: index + 1, historicalCost: row.s500.cost, design: L.candidate(c, design).design});
    if (selected.length === 10) break;
  }
  if (selected.length !== 10) throw Error(`C${c}: found only ${selected.length} distinct stable structures`);
  return selected;
}

function plan(profileName) {
  const profile = profiles[profileName];
  if (!profile) throw Error('Expected pilot, full, warm-pilot or warm-full');
  const seeds = ['screen', 'polish', 'select', 'holdout'].flatMap(k => profile[k]);
  if (new Set(seeds).size !== seeds.length) throw Error('Seed phases overlap');
  const original = read(path.join(root, scorePath));
  const archive = JSON.parse(original);
  const sources = cases.map(c => selectStructures(archive, c));
  const maps = cases.map(c => {
    const csv = read(path.join(root, baselinePath(c)));
    const design = L.parseDesign(csv);
    const pool = initialPool(c, design, design, archive, profile);
    return {baseline: csv, home: setup(design), pool};
  });
  return {version: 1, profileName, profile, beta, code: codeDigest(profile), archiveSha: L.sha(original), sources, maps};
}

function evaluate(c, text, seeds, details = false) {
  return evaluateSeeds(c, text, seeds, {details});
}

function evaluator(manifest, which) {
  const seeds = manifest.profile[which];
  const baselines = cases.map(c => {
    const score = evaluate(c, at(manifest.maps, c).baseline, seeds);
    if (score.pooled_cost == null) throw Error(`Historical baseline rejected in C${c}/${which}`);
    return score.pooled_cost;
  });
  const cache = new Map();
  function local(c, design) {
    const text = L.designText(design);
    const key = c + ':' + L.sha(text);
    if (!cache.has(key)) {
      const result = evaluate(c, text, seeds);
      cache.set(key, {cost: result.pooled_cost, rejected: result.rejected.length});
    }
    return cache.get(key);
  }
  function shared(source, model) {
    const costs = cases.map(c => local(c, N.materialize(source.design.nodes, model, at(envs, c), at(model.setups, c))));
    return {model, ...metrics(costs, baselines)};
  }
  return {local, shared, baselines};
}

function metrics(costs, baselines) {
  const rejected = costs.reduce((sum, row) => sum + row.rejected, 0);
  const losses = costs.map((row, i) => row.cost == null ? null : row.cost / baselines[i] - 1);
  const stable = losses.filter(Number.isFinite);
  const mean = stable.length ? stable.reduce((sum, x) => sum + x, 0) / stable.length : null;
  const worst = stable.length ? Math.max(...stable) : null;
  const objective = rejected === 0 ? (1 - beta) * mean + beta * worst : null;
  return {costs, losses, rejected, mean, worst, objective};
}
const compare = (a, b) => a.rejected - b.rejected || (a.objective ?? a.mean ?? Infinity) -
  (b.objective ?? b.mean ?? Infinity);

function startModel(manifest, source, family, modeSet) {
  const normalized = family === 'normalized';
  const modes = normalized ? modeSet : Object.fromEntries(Object.keys(N.modes).map(f => [f, 'absolute']));
  const scales = at(envs, source.origin).scales(source.design.dir);
  const coefficients = Object.fromEntries(source.design.nodes.map(n =>
    [n.id, N.coefficient(n.f, modes[n.f], n.th, scales)]));
  const setups = manifest.maps.map(map => map.home);
  setups[source.origin - 1] = setup(source.design);
  return {modes, coefficients, setups};
}

const pick = (array, random) => array[Math.floor(random() * array.length)];
const widths = [0.10, 0.25, 0.55];
function perturb(model, source, family, maps, current, random, index) {
  const next = structuredClone(model);
  const nodes = source.design.nodes.filter(n => n.f !== 'urg');
  const action = index % 7;
  if (action >= 4 || !nodes.length) {
    const preferred = current.losses.reduce((best, loss, i, list) =>
      (loss ?? Infinity) > (list[best] ?? Infinity) ? i : best, 0);
    const target = random() < 0.6 ? preferred + 1 : pick(cases, random);
    const env = at(envs, target);
    const d = at(next.setups, target);
    const pool = at(maps, target).pool;
    if (action === 4 || random() < 0.5) {
      const delta = pick([-2, -1, 1, 2], random);
      d.fleet = Math.max(env.p.nMin, Math.min(env.p.nMax, d.fleet + delta));
    }
    if (action === 5 || action === 6) {
      d.dir = pick([...new Set([...pool.directions, ...env.reversals(d.dir)])], random);
    }
    return next;
  }
  const node = pick(nodes, random);
  const {f, id} = node;
  if (family === 'normalized' && action === 0) {
    const oldMode = next.modes[f];
    const newMode = pick(N.modes[f].filter(mode => mode !== oldMode), random);
    const sourceEnv = at(envs, source.origin);
    const sourceSetup = at(next.setups, source.origin);
    const values = sourceEnv.scales(sourceSetup.dir);
    const original = N.materialize(source.design.nodes, next, sourceEnv, sourceSetup).nodes;
    for (const other of original.filter(n => n.f === f)) {
      next.coefficients[other.id] = N.coefficient(f, newMode, other.th, values);
    }
    next.modes[f] = newMode;
    return next;
  }
  const coeff = next.coefficients[id];
  const multiplier = 1 + pick(widths, random) * (random() < 0.5 ? -1 : 1);
  const mode = next.modes[f];
  if (mode === 'quantile') next.coefficients[id] = Math.max(0, Math.min(1, coeff + (multiplier - 1) / 2));
  else if (f === 'qo') next.coefficients[id] = Math.max(-1, coeff + pick([-2, -1, 1, 2, 4], random));
  else next.coefficients[id] = coeff === 0 ? (mode === 'absolute' && f !== 'w' ? 10 : 0.01) : coeff * multiplier;
  return next;
}

function tune(manifest, source, evaluator, family, budget, seeds, salt) {
  const random = rng(salt + 107 * source.origin + Number(source.id.split('-')[1]));
  const rows = [];
  const seen = new Set();
  const score = model => {
    const key = digest(model);
    if (seen.has(key)) return;
    seen.add(key);
    rows.push(evaluator.shared(source, model));
    rows.sort(compare);
  };
  for (const model of seeds) score(model);
  for (let i = 0; rows.length < budget && i < budget * 10; i++) {
    const parent = i % 5 === 0 ? pick(rows.slice(0, 3), random) : rows[0];
    score(perturb(parent.model, source, family, manifest.maps, parent, random, i));
  }
  return {trials: rows.length, top: rows.slice(0, 2)};
}

function publishedModels(manifest, source, family) {
  return [startModel(manifest, source, family, N.initial),
    ...(family === 'normalized' ? [startModel(manifest, source, family,
      {de: 'quantile', dl: 'quantile', w: 'arrival', qo: 'load'})] : [])];
}

function tuneWarm(manifest, source, evaluator, family, budget, salt, rough, select) {
  const casesFit = cases.map(c => W.tune({
    source, map: at(manifest.maps, c), env: at(envs, c), stats: warmStats, target: c,
    family, budget, local: evaluator.local, salt, carried: rough ? [at(rough.model.byCase, c)] : []
  }));
  const chosen = casesFit.map((fit, i) => select
    ? fit.top.map(({design}) => ({design, ...select.local(i + 1, design)}))
      .sort((a, b) => a.rejected - b.rejected || (a.cost ?? Infinity) - (b.cost ?? Infinity))[0]
    : fit.top[0]);
  const model = {byCase: chosen.map(result => result.design)};
  return {trials: casesFit.reduce((sum, fit) => sum + fit.trials, 0),
    starts: casesFit.map(fit => fit.starts), top: [{model, ...metrics(chosen, (select || evaluator).baselines)}]};
}

function bestStarts(variants, select) {
  const from = [];
  const byCase = [];
  const costs = cases.map((_, i) => {
    const a = variants.raw_start.selected, b = variants.scaled_start.selected;
    const left = a.costs[i], right = b.costs[i];
    const useScaled = (right.rejected - left.rejected ||
      (right.cost ?? Infinity) - (left.cost ?? Infinity)) < 0;
    from.push(useScaled ? 'scaled_start' : 'raw_start');
    byCase.push((useScaled ? b : a).model.byCase[i]);
    return useScaled ? right : left;
  });
  return {selected: {model: {byCase, from}, ...metrics(costs, select.baselines)}};
}

function designFor(source, variant, target) {
  const {model} = variant.selected;
  return model.byCase ? at(model.byCase, target)
    : N.materialize(source.design.nodes, model, at(envs, target), at(model.setups, target));
}

function qualify(manifest, c) {
  const profile = manifest.profile;
  const screen = evaluator(manifest, 'screen');
  const families = familiesFor(manifest);
  const rows = at(manifest.sources, c).map(source => ({
    source: source.id,
    byFamily: Object.fromEntries(families.map(family => [family,
      profile.warm ? tuneWarm(manifest, source, screen, family, profile.screenBudget, 109)
        : tune(manifest, source, screen, family, profile.screenBudget, publishedModels(manifest, source, family), 109)]))
  }));
  const finalists = new Set(families.flatMap(family => [...rows]
    .sort((a, b) => compare(a.byFamily[family].top[0], b.byFamily[family].top[0]))
    .slice(0, profile.finalists).map(row => row.source)));
  return {origin: c, manifest: digest(manifest), rows, finalists: [...finalists]};
}

function refine(manifest, q) {
  const polish = evaluator(manifest, 'polish');
  const selection = evaluator(manifest, 'select');
  const profile = manifest.profile;
  const chosen = q.finalists.map(id => {
    const source = at(manifest.sources, q.origin).find(x => x.id === id);
    const rough = q.rows.find(row => row.source === id);
    const variants = Object.fromEntries(familiesFor(manifest).map(family => {
      if (profile.warm) {
        const fit = tuneWarm(manifest, source, polish, family, profile.polishBudget, 307, rough.byFamily[family].top[0], selection);
        return [family, {trials: fit.trials, starts: fit.starts, selected: fit.top[0]}];
      }
      const trained = tune(manifest, source, polish, family, profile.polishBudget,
        rough.byFamily[family].top.map(x => x.model), 307);
      const selected = trained.top.map(result => selection.shared(source, result.model)).sort(compare)[0];
      return [family, {trials: trained.trials, selected}];
    }));
    if (profile.warm) {
      variants.best_start = bestStarts(variants, selection);
      return {source, variants};
    }
    const local = cases.map(c => tuneLocal(manifest, source, c));
    return {source, variants, local};
  });
  return {origin: q.origin, manifest: digest(manifest), qualification: q, chosen};
}

function transfer(manifest, source, c) {
  const design = {...at(manifest.maps, c).home, nodes: source.design.nodes};
  return L.designText(design);
}

function tuneLocal(manifest, source, c) {
  const {profile} = manifest;
  const direct = transfer(manifest, source, c);
  const pool = at(manifest.maps, c).pool;
  const starts = {directions: pool.directions.slice(0, 3), fleet: pool.fleet.slice(0, 3)};
  const choices = [direct];
  try {
    const result = search(c, direct, source.structure, starts, {budget: profile.localBudget, shortlist: 2},
      profile.polish, 301 + Number(source.id.split('-')[1]));
    choices.push(...result.shortlist.map(row => row.text));
  } catch (error) {
    if (!/No stable training candidate|^Only \d+ distinct evaluations/.test(error.message)) throw error;
  }
  const scored = [...new Set(choices)].map(text => {
    const {pooled_cost: cost, rejected} = evaluate(c, text, profile.select);
    return {text, cost, rejected: rejected.length};
  });
  return scored.sort((a, b) => a.rejected - b.rejected || (a.cost ?? Infinity) - (b.cost ?? Infinity))[0];
}

function freeze(manifest, parts) {
  const expected = digest(manifest);
  const chosen = parts.flatMap((part, i) => {
    const c = i + 1;
    if (part.origin !== c || part.manifest !== expected ||
        part.qualification.rows.map(row => row.source).join() !== at(manifest.sources, c).map(row => row.id).join() ||
        part.chosen.map(row => row.source.id).join() !== part.qualification.finalists.join()) {
      throw Error('Invalid or incomplete qualification C' + c);
    }
    for (const {source, variants, local} of part.chosen) {
      const original = at(manifest.sources, c).find(x => x.id === source.id);
      if (digest(source) !== digest(original)) throw Error('Source changed');
      for (const family of resultFamilies(manifest)) {
        for (const target of cases) {
          const design = designFor(source, variants[family], target);
          if (!at(envs, target).direction(design.dir) || structure(target, design) !== source.structure) {
            throw Error('Invalid setup or changed tree');
          }
        }
      }
      if (local?.some(({text}, i) => structure(i + 1, L.parseDesign(text)) !== source.structure)) {
        throw Error('Local optimization changed tree');
      }
    }
    return part.chosen;
  });
  const leaders = Object.fromEntries(resultFamilies(manifest).map(family => [family,
    [...chosen].sort((a, b) => compare(a.variants[family].selected, b.variants[family].selected))[0].source.id]));
  return {manifest: expected, chosen, leaders};
}

function holdout(manifest, frozen, c) {
  if (frozen.manifest !== digest(manifest)) throw Error('Plan and freeze do not match');
  const seedList = manifest.profile.holdout;
  const evaluateOne = text => evaluate(c, text, seedList, true);
  const baseline = evaluateOne(at(manifest.maps, c).baseline);
  if (baseline.pooled_cost == null) throw Error('Historical holdout baseline rejected in C' + c);
  const cache = new Map();
  const rows = frozen.chosen.flatMap(({source, variants, local}) => {
    const sets = {
      transfer: transfer(manifest, source, c),
      ...(local ? {local: at(local, c).text} : {}),
      ...Object.fromEntries(resultFamilies(manifest).map(family =>
        [family, L.designText(designFor(source, variants[family], c))]))
    };
    return Object.entries(sets).map(([arm, text]) => {
      if (structure(c, L.parseDesign(text)) !== source.structure) throw Error('Answer structure changed');
      if (!cache.has(text)) cache.set(text, evaluateOne(text));
      return {id: source.id, arm, text, evaluation: cache.get(text)};
    });
  });
  return {target: c, frozen: digest(frozen), baseline, rows};
}

const csv = (rows) => rows.map(row => row.map(value => value == null ? '' :
  '"' + String(value).replaceAll('"', '""') + '"').join(',')).join('\n') + '\n';

function report(manifest, frozen, selections, grades, dir) {
  const families = resultFamilies(manifest);
  const arms = ['transfer', ...(manifest.profile.warm ? [] : ['local']), ...families];
  const testedFamilies = familiesFor(manifest);
  const starts = [['source', 'phase', 'arm', 'target', 'kind', 'w_scale', 'fleet', 'fleet_estimate',
    'cycle_minutes', 'arrival_per_minute', 'direction', 'thresholds', 'training_cost', 'rejected']];
  const recordStarts = (source, phase, arm, byCase) => byCase.forEach((rows, i) => {
    for (const row of rows) starts.push([source, phase, arm, i + 1, row.kind, row.timing, row.design.fleet,
      row.fleetEstimate, row.cycleMinutes, row.arrivalRate, row.design.dir,
      row.design.nodes.map(node => node.th).join('|'), row.cost, row.rejected]);
  });
  const answers = path.join(dir, 'answers');
  fs.mkdirSync(answers);
  const candidates = [['source', 'origin', 'archive_rank', 'archive_cost', 'answer_sha12', 'tree_sha256',
    'promoted', ...testedFamilies.map(f => f + '_screen_J'), ...testedFamilies.map(f => f + '_rejected')]];
  for (const q of selections) for (const row of q.qualification.rows) {
    const source = at(manifest.sources, q.origin).find(x => x.id === row.source);
    const scores = testedFamilies.map(f => row.byFamily[f].top[0]);
    candidates.push([source.id, source.origin, source.historicalRank, source.historicalCost, source.answer, source.structure,
      q.qualification.finalists.includes(source.id), ...scores.map(x => x.objective), ...scores.map(x => x.rejected)]);
    if (manifest.profile.warm) {
      for (const f of testedFamilies) recordStarts(source.id, 'screen', f, row.byFamily[f].starts);
    }
  }
  const perCase = [['source', 'arm', 'target', 'holdout_cost', 'historical_cost', 'loss', 'rejected']];
  const perSeed = [['source', 'arm', 'target', 'seed', 'cost', 'rejection']];
  const models = [['source', 'arm', 'selection_J', 'holdout_J', 'holdout_mean_loss', 'holdout_worst_loss', 'holdout_rejected']];
  const summary = [manifest.profile.warm ? '# 스케일링 초기값 비교 실험' : '# 배차 트리 정규화 실험', '',
    manifest.profile.holdout.length < 500 ? '파일럿. 이 점수는 파이프라인 확인용이다.' : '후보 확정 후 별도 500개 시드로 평가했다.',
    '', `케이스별 후보 10개 × 5, 정밀 탐색에 진출한 구조 ${frozen.chosen.length}개.`,
    '', '## 선택 시드에서 확정한 비교 대상', '',
    '| 모드 | 구조 | C1 | C2 | C3 | C4 | C5 | 평균 손실 | 최악 손실 | J | 반려 |',
    '|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|'];
  const format = x => x == null ? '—' : (100 * x).toFixed(2) + '%';
  const number = x => x == null ? '반려' : x.toFixed(2);
  const baselines = grades.map(g => g.baseline.pooled_cost);
  for (const g of grades) {
    if (g.frozen !== digest(frozen)) throw Error('Evaluation did not use frozen candidates');
    for (const seed of g.baseline.per_seed) perSeed.push(['historical', 'historical', g.target, seed.seed, seed.cost, seed.rejection]);
  }
  for (const {source, variants} of frozen.chosen) for (const arm of arms) {
    const rows = grades.map(g => g.rows.find(row => row.id === source.id && row.arm === arm));
    const costs = rows.map(row => ({cost: row.evaluation.pooled_cost, rejected: row.evaluation.rejected.length}));
    const value = metrics(costs, baselines);
    models.push([source.id, arm, variants[arm]?.selected.objective, value.objective, value.mean, value.worst, value.rejected]);
    for (const c of cases) {
      const row = at(rows, c);
      perCase.push([source.id, arm, c, at(costs, c).cost, at(baselines, c), at(value.losses, c), at(costs, c).rejected]);
      for (const seed of row.evaluation.per_seed) perSeed.push([source.id, arm, c, seed.seed, seed.cost, seed.rejection]);
      write(path.join(answers, `${source.id}-${arm}-C${c}.csv`), row.text);
    }
    for (const family of families) if (source.id === frozen.leaders[family] && arm === family) {
      summary.push(`| ${arm} | ${source.id} | ${costs.map(row => number(row.cost)).join(' | ')} | ${format(value.mean)} | ${format(value.worst)} | ${format(value.objective)} | ${value.rejected} |`);
    }
  }
  summary.push('', '손실률은 대상 지도 기존 공동 탐색 답안의 동일 시드 비용을 기준으로 계산했다.',
    'J는 평균 손실률과 최악 손실률에 각각 0.5를 곱해 더한 값이다. 반려가 있으면 J는 비운다.',
    '각 모드의 대표는 선택 시드에서 고정했고, 최종 시드 결과는 평가에만 사용했다.', '');
  if (manifest.profile.warm) {
    for (const {source, variants} of frozen.chosen) {
      for (const f of testedFamilies) recordStarts(source.id, 'polish', f, variants[f].starts);
    }
    write(path.join(dir, 'starts.csv'), csv(starts));
    summary.push(
      '## 검증과 해석의 역할', '',
      '- 코드가 구조·합법 방향·허용 대수와 시드 분리를 검증한다. 원본과 스케일링 시작점은 같은 예산으로 비교한다.',
      '- 스케일링은 초기화에 사용한다. 이후 지도마다 거리·시간·대기건수 임계값, 방향과 대수를 독립 튜닝했다.',
      '- best_start는 선택 시드에서 지도별로 고른 시작 방식의 결과를 모았다. 종합 지표는 후보 비교와 집계에 사용했다.',
      '- AI의 역할은 이 자료를 받았을 때 비용의 원인을 해석하고 분기 제거·대수 변경 같은 다음 대조를 제안하는 것이다. 이 실험의 점수와 채택은 코드가 계산했다.', '');
  }
  write(path.join(dir, 'candidates.csv'), csv(candidates));
  write(path.join(dir, 'results.csv'), csv(perCase));
  write(path.join(dir, 'per_seed.csv'), csv(perSeed));
  write(path.join(dir, 'models.csv'), csv(models));
  write(path.join(dir, 'summary.md'), summary.join('\n'));
}

const [command, out, argument] = process.argv.slice(2);
if (!out) throw Error('Usage: wide.cjs plan|search|freeze|evaluate|report OUTPUT [pilot|full|warm-pilot|warm-full|CASE]');
const output = path.resolve(out);
const save = (name, value) => write(path.join(output, name), data(value));
const load = name => readJson(path.join(output, name));
const c = Number(argument);
if (command === 'plan') {
  fs.mkdirSync(output, {recursive: true});
  save('manifest.json', plan(argument));
} else {
  const manifest = load('manifest.json');
  if (manifest.code !== codeDigest(manifest.profile)) throw Error('Code changed after planning');
  const selectionName = c => `selection-${c}.json`;
  const resultName = c => `evaluation-${c}.json`;
  if (command === 'search' || command === 'evaluate') {
    if (!cases.includes(c)) throw Error('Case must be 1–5');
    if (command === 'search') save(selectionName(c), refine(manifest, qualify(manifest, c)));
    else save(resultName(c), holdout(manifest, load(frozenPath), c));
  } else if (command === 'freeze') save(frozenPath, freeze(manifest, cases.map(c => load(selectionName(c)))));
  else if (command === 'report') report(manifest, load(frozenPath),
    cases.map(c => load(selectionName(c))), cases.map(c => load(resultName(c))), output);
  else throw Error('Unknown command');
}
