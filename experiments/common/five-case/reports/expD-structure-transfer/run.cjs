'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {performance} = require('node:perf_hooks');
const L = require('../../lib.cjs');
const {rng} = require('../../search.cjs');
const {evaluateSeeds, initialPool, mapTools, search, structure} = require('./search.cjs');

const root = path.resolve(__dirname, '../../../../..');
const cases = [1, 2, 3, 4, 5];
const range = (start, end) => Array.from({length: end - start + 1}, (_, i) => start + i);
const profiles = {
  pilot: {training: [1, 2], selection: range(101, 105), evaluation: range(301, 305),
    budget: 20, restarts: [19], directions: 2, fleetOffsets: [0, 3, 8], shortlist: 2},
  full: {training: [...range(1, 10), ...range(16, 25)], selection: range(101, 500),
    evaluation: range(1000001, 1000500), budget: 100, restarts: [19, 53, 97],
    directions: 6, fleetOffsets: [-4, -2, 0, 3, 8], shortlist: 2}
};
const publicSeeds = range(11, 15);
const relative = file => path.join(root, file);
const read = file => fs.readFileSync(file, 'utf8');
const readJson = file => JSON.parse(read(file));
const jsonText = data => JSON.stringify(data, null, 2) + '\n';
const write = (file, data) => fs.writeFileSync(file, data, {flag: 'wx'});
const writeJson = (file, data) => write(file, jsonText(data));
const byCase = (data, target) => data.find(row => row.target === target);
const transferPath = 'experiments/common/five-case/reports/expC-transfer';
const projectFiles = ['simulator/score.cjs', 'simulator/internal/jsim.cjs', 'simulator/internal/inputs.json',
  'experiments/common/five-case/lib.cjs', 'experiments/common/five-case/inputs.json',
  'experiments/common/five-case/ils.cjs', 'experiments/common/five-case/search.cjs',
  path.relative(root, __filename), path.relative(root, path.join(__dirname, 'search.cjs'))];
const codeHashes = () => Object.fromEntries(projectFiles.map(file => [file, L.sha(read(relative(file)))]));
const normalize = text => L.lf(text).trim() + '\n';

function snapshot(target, file) {
  const text = read(relative(file));
  const design = L.parseDesign(text);
  if (!mapTools(target).direction(design.dir)) throw Error(`Invalid direction in ${file}`);
  L.validate(target, design);
  if (design.nodes.some((node, index) => node.id !== index + 1)) throw Error(`Non-sequential nodes in ${file}`);
  return {file, sha: L.sha(text), text, structure: structure(target, design)};
}

function plan(name) {
  const profile = profiles[name];
  if (!profile) throw Error('Use pilot or full');
  const allSeeds = [...profile.training, ...profile.selection, ...profile.evaluation, ...publicSeeds];
  if (new Set(allSeeds).size !== allSeeds.length) throw Error('Stages must use disjoint seeds');
  const resultFile = `${transferPath}/result.json`;
  const archiveFile = 'experiments/common/five-case/team/scores.json';
  const source = readJson(relative(resultFile));
  const archive = readJson(relative(archiveFile));
  const diagonals = cases.map(c => snapshot(c, `${transferPath}/t${c}_c${c}.csv`));
  const inputs = cases.map(target => {
    const home = diagonals[target - 1];
    const historical = snapshot(target, `best/case${target}-robust.csv`);
    return {
      target, historical, pool: initialPool(target, L.parseDesign(home.text), L.parseDesign(historical.text), archive, profile),
      transfer: cases.map(from => {
        const arm = snapshot(target, `${transferPath}/t${from}_c${target}.csv`);
        if (arm.structure !== diagonals[from - 1].structure) throw Error(`Transfer structure mismatch ${from},${target}`);
        const transplanted = L.parseDesign(arm.text);
        const original = L.parseDesign(diagonals[from - 1].text);
        const destination = L.parseDesign(home.text);
        if (L.treeText(transplanted.nodes) !== L.treeText(original.nodes) ||
            transplanted.dir !== destination.dir || transplanted.fleet !== destination.fleet) {
          throw Error(`Transfer input mismatch ${from},${target}`);
        }
        return {from, recordedSource: source.best[from], recordedCost: source.res[`${from},${target}`], ...arm};
      })
    };
  });
  return {version: 1, name, profile, publicSeeds, code: codeHashes(), inputs,
    upstream: Object.fromEntries([resultFile, archiveFile].map(file => [file, L.sha(read(relative(file)))]))};
}

function loadPlan(dir) {
  const manifest = readJson(path.join(dir, 'manifest.json'));
  if (jsonText(manifest.code) !== jsonText(codeHashes())) throw Error('Evaluation or experiment code changed after plan');
  return manifest;
}

function selectTarget(manifest, target) {
  const {profile} = manifest;
  const input = byCase(manifest.inputs, target);
  const cells = input.transfer.map(arm => {
    const start = performance.now();
    const attempts = profile.restarts.map(restart => search(target, arm.text, arm.structure, input.pool,
      profile, profile.training, restart));
    const unique = new Map(attempts.flatMap(attempt => attempt.shortlist).map(row => [row.sha, row]));
    const shortlist = [...unique.values()].map(row => {
      const result = evaluateSeeds(target, row.text, profile.selection);
      return {...row, selectionCost: result.pooled_cost, selectionRejected: result.rejected};
    }).sort((a, b) => (a.selectionCost ?? Infinity) - (b.selectionCost ?? Infinity) || a.sha.localeCompare(b.sha));
    if (shortlist[0]?.selectionCost == null) throw Error(`No stable selection candidate in C${arm.from}→C${target}`);
    const winner = shortlist[0];
    if (structure(target, L.parseDesign(winner.text)) !== arm.structure) throw Error('Selected structure changed');
    console.log(`C${arm.from}→C${target} selected at ${winner.selectionCost}`);
    return {from: arm.from, structure: arm.structure, winner, shortlist,
      trials: attempts.reduce((sum, attempt) => sum + attempt.trials, 0),
      rejectedTrials: attempts.reduce((sum, attempt) => sum + attempt.rejectedTrials, 0),
      milliseconds: Math.round(performance.now() - start)};
  });
  return {target, manifest: L.sha(jsonText(manifest)), cells};
}

function freeze(manifest, dir) {
  const manifestHash = L.sha(jsonText(manifest));
  const freezeRows = cases.map(target => {
    const chosen = readJson(path.join(dir, `selection-${target}.json`));
    const targetInput = byCase(manifest.inputs, target);
    if (chosen.target !== target || chosen.manifest !== manifestHash ||
        chosen.cells.map(x => x.from).join(',') !== cases.join(',')) throw Error(`Bad selection shard ${target}`);
    for (const cell of chosen.cells) {
      const expected = targetInput.transfer[cell.from - 1].structure;
      if (cell.trials !== manifest.profile.budget * manifest.profile.restarts.length ||
          cell.winner.selectionCost == null || cell.winner.selectionRejected.length ||
          L.sha(cell.winner.text) !== cell.winner.sha || cell.structure !== expected ||
          structure(target, L.parseDesign(cell.winner.text)) !== expected) throw Error(`Bad selected candidate ${cell.from},${target}`);
    }
    return chosen;
  });
  return {manifest: manifestHash, selections: freezeRows};
}

function scoreTarget(manifest, frozen, target) {
  if (frozen.manifest !== L.sha(jsonText(manifest))) throw Error('Freeze and plan mismatch');
  const input = byCase(manifest.inputs, target);
  const chosen = byCase(frozen.selections, target);
  const candidates = [
    ...input.transfer.map(arm => ({arm: 'C', from: arm.from, ...arm, cost: arm.recordedCost})),
    ...chosen.cells.map(cell => ({arm: 'D', from: cell.from, sha: cell.winner.sha, text: cell.winner.text,
      structure: cell.structure, cost: cell.winner.selectionCost, trials: cell.trials,
      rejectedTrials: cell.rejectedTrials, milliseconds: cell.milliseconds,
      selectionEvaluations: cell.shortlist.length})),
    {arm: 'historical_full_search', from: target, ...input.historical}
  ];
  return {target, freeze: L.sha(jsonText(frozen)), candidates: candidates.map(candidate => {
    if (L.sha(candidate.text) !== candidate.sha ||
        structure(target, L.parseDesign(candidate.text)) !== candidate.structure) throw Error('Candidate integrity failure');
    const evaluation = evaluateSeeds(target, candidate.text, manifest.profile.evaluation, {details: true});
    const dashboard = evaluateSeeds(target, candidate.text, manifest.publicSeeds);
    return {...candidate, evaluation, dashboard};
  })};
}

function pairedInterval(candidate, baseline) {
  const a = candidate.evaluation.per_seed;
  const b = baseline.evaluation.per_seed;
  if (a.length !== b.length || a.some((row, i) => row.seed !== b[i].seed)) throw Error('Mismatched paired seeds');
  if (a.some((row, i) => !Number.isFinite(row.cost) || !Number.isFinite(b[i].cost))) return null;
  const differences = a.map((row, i) => row.cost - b[i].cost);
  const mean = values => values.reduce((sum, x) => sum + x, 0) / values.length;
  const random = rng(9953);
  const samples = Array.from({length: 4000}, () => mean(differences.map(() =>
    differences[Math.floor(random() * differences.length)]))).sort((a, b) => a - b);
  return {mean: mean(differences), low: samples[99], high: samples[3899]};
}

const csv = rows => rows.map(row => row.map(x => {
  if (x == null) return '';
  const value = String(x);
  return /[",\r\n]/.test(value) ? '"' + value.replaceAll('"', '""') + '"' : value;
}).join(',')).join('\n') + '\n';
const round = number => number == null ? null : +number.toFixed(4);
const loss = (a, b) => a == null || b == null || b <= 0 ? null : 100 * (a - b) / b;

function renderHeatmap(file, title, matrix, percentage = false) {
  const values = matrix.flat().filter(Number.isFinite);
  const max = Math.max(1, ...values.map(Math.abs));
  const svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="720" height="380" viewBox="0 0 720 380">',
    '<rect width="720" height="380" fill="#fff"/>',
    `<text x="25" y="35" fill="#102840" font-family="sans-serif" font-size="21">${title}</text>`,
    '<g font-size="15" fill="#102840" text-anchor="middle" font-family="sans-serif">'];
  for (const target of cases) svg.push(`<text x="${112 + 110 * (target - 1)}" y="72">Target C${target}</text>`);
  for (const from of cases) {
    svg.push(`<text x="33" y="${110 + 51 * (from - 1)}">C${from}</text>`);
    for (const target of cases) {
      const value = matrix[from - 1][target - 1];
      const x = 60 + 110 * (target - 1);
      const y = 83 + 51 * (from - 1);
      const shade = value == null ? '#e8edf1' : percentage
        ? (value < 0 ? '#189675' : '#dc7649') : '#3073b5';
      const opacity = value == null ? 1 : 0.1 + 0.40 * Math.abs(value) / max;
      const label = value == null ? 'Rejected' : value.toFixed(percentage ? 2 : 1) + (percentage ? '%' : '');
      svg.push(`<rect x="${x}" y="${y}" rx="3" width="104" height="46" fill="${shade}" fill-opacity="${opacity}"/>`,
        `<text x="${x + 52}" y="${y + 28}">${label}</text>`);
    }
  }
  svg.push('</g></svg>');
  write(file, svg.join('\n') + '\n');
}

function report(manifest, frozen, dir) {
  const best = path.join(dir, 'best');
  fs.mkdirSync(best);
  const results = [['source', 'target', 'arm', 'candidate_sha256', 'structure_sha256', 'direction', 'fleet',
    'thresholds', 'evaluation_pooled_cost', 'fleet_cost', 'waiting_cost', 'urgent_cost', 'rejections',
    'public_11_15', 'public_rejections', 'selection_cost', 'training_candidates', 'training_rejected_candidates',
    'selection_unique_candidates', 'training_seed_evaluations', 'selection_seed_evaluations', 'search_wall_ms',
    'loss_vs_d_diagonal_pct', 'loss_vs_historical_full_search_pct', 'recovery_fraction',
    'paired_mean_seed_difference_vs_d_diagonal', 'paired_ci_low', 'paired_ci_high']];
  const perSeed = [['source', 'target', 'arm', 'seed', 'cost', 'fleet_cost', 'waiting_cost', 'urgent_cost',
    'urgent_p95', 'rejection', 'max_queue', 'end_queue']];
  const matrix = () => cases.map(() => []);
  const cScores = matrix(), dScores = matrix(), relativeLoss = matrix();
  const freezeHash = L.sha(jsonText(frozen));
  for (const target of cases) {
    const scored = readJson(path.join(dir, `evaluation-${target}.json`));
    if (scored.target !== target || scored.freeze !== freezeHash || scored.candidates.length !== 11) throw Error('Bad evaluation shard');
    const baseline = scored.candidates.find(c => c.arm === 'D' && c.from === target);
    const historical = scored.candidates.find(c => c.arm === 'historical_full_search');
    for (const candidate of scored.candidates) {
      const {arm, from, evaluation: e, dashboard} = candidate;
      if (e.per_seed.map(x => x.seed).join(',') !== manifest.profile.evaluation.join(',')) throw Error('Bad evaluation seeds');
      const d = L.parseDesign(candidate.text);
      const comparator = baseline.evaluation.pooled_cost;
      const relative = arm === 'D' ? loss(e.pooled_cost, comparator) : null;
      const cCost = scored.candidates.find(c => c.arm === 'C' && c.from === from)?.evaluation.pooled_cost;
      const recovery = arm === 'D' && e.pooled_cost != null && cCost != null && comparator != null && cCost > comparator
        ? (cCost - e.pooled_cost) / (cCost - comparator) : null;
      const interval = arm === 'D' ? pairedInterval(candidate, baseline) : null;
      if (arm === 'C') cScores[from - 1][target - 1] = e.pooled_cost;
      if (arm === 'D') {
        dScores[from - 1][target - 1] = e.pooled_cost;
        relativeLoss[from - 1][target - 1] = relative;
        write(path.join(best, `t${from}_c${target}.csv`), candidate.text);
      }
      results.push([from, target, arm, candidate.sha, candidate.structure, d.dir, d.fleet,
        d.nodes.map(n => n.th).join('|'), e.pooled_cost, round(e.pooled?.fleet_cost), round(e.pooled?.waiting_cost),
        round(e.pooled?.urgent_cost), e.rejected.length, dashboard.pooled_cost, dashboard.rejected.length,
        arm === 'D' ? candidate.cost : null, candidate.trials, candidate.rejectedTrials, candidate.selectionEvaluations,
        candidate.trials == null ? null : candidate.trials * manifest.profile.training.length,
        candidate.selectionEvaluations == null ? null : candidate.selectionEvaluations * manifest.profile.selection.length,
        candidate.milliseconds, round(relative), arm === 'D' ? round(loss(e.pooled_cost, historical.evaluation.pooled_cost)) : null,
        round(recovery), round(interval?.mean), round(interval?.low), round(interval?.high)]);
      for (const row of e.per_seed) perSeed.push([from, target, arm, row.seed, round(row.cost), round(row.fleet_cost),
        round(row.waiting_cost), round(row.urgent_cost), round(row.urgent_p95), row.rejection, row.max_queue, row.end_queue]);
    }
  }
  write(path.join(dir, 'results.csv'), csv(results));
  write(path.join(dir, 'per_seed.csv'), csv(perSeed));
  renderHeatmap(path.join(dir, 'expC-cost.svg'), 'Experiment C | frozen-rule transfer', cScores);
  renderHeatmap(path.join(dir, 'expD-cost.svg'), 'Experiment D | structure transfer costs', dScores);
  renderHeatmap(path.join(dir, 'expD-relative.svg'), 'Experiment D | loss vs. reoptimized home structure', relativeLoss, true);
  const markdown = (values, percent = false) => [
    '| 출발 / 대상 | C1 | C2 | C3 | C4 | C5 |', '|---|---:|---:|---:|---:|---:|',
    ...values.map((row, i) => `| C${i + 1} | ${row.map(x => x == null ? '반려' : x.toFixed(2) + (percent ? '%' : '')).join(' | ')} |`)
  ].join('\n');
  const summary = relativeLoss.map((row, i) => {
    const values = row.filter((x, j) => j !== i && x != null);
    const average = values.length ? values.reduce((sum, x) => sum + x, 0) / values.length : null;
    const worst = values.length ? Math.max(...values) : null;
    return `| C${i + 1} | ${values.filter(x => x <= 1).length}/4 | ${4 - values.length} | ${round(average) ?? '—'} | ${round(worst) ?? '—'} |`;
  });
  const label = manifest.name === 'pilot' ? '파일럿 결과이며 최종 순위에 사용하지 않는다.' : '후보 고정 후 별도 평가 시드에서 측정했다.';
  write(path.join(dir, 'analysis.md'), [
    '# 실험 D 결과', '', label, '',
    '## 실험 C · 완성 규칙 무조정 이식', '', markdown(cScores), '',
    '## 실험 D · 구조 고정 재최적화', '', markdown(dScores), '',
    '## 대상 지도 자기 구조 대비 상대 손실', '', markdown(relativeLoss, true), '',
    '| 출발 구조 | +1% 이내 | 비교 불가 | 타 지도 평균 손실(%) | 타 지도 최대 손실(%) |',
    '|---|---:|---:|---:|---:|', ...summary, '',
    '비용은 낮을수록 좋다. +1%는 실용적 참고선이다. 비교 불가는 해당 후보나 기준안이 반려된 경우다.',
    '회복률은 동일 시드의 (C−D)/(C−대상 D 대각선)이다. 분모가 양수일 때 산출했다.',
    '95% 대응 부트스트랩 구간은 시드별 비용 차이 평균을 대상으로 한다. 순위에는 공통 평가기의 묶음 비용을 사용했다.',
    '기존 공동 탐색 답안은 동일 시드에서 재채점한 역사적 비교 기준이다.', ''
  ].join('\n'));
}

const [command, dirArg, value] = process.argv.slice(2);
if (!dirArg) throw Error('Usage: node run.cjs plan|search|freeze|evaluate|report OUTPUT [pilot|full|CASE]');
const dir = path.resolve(dirArg);
if (command === 'plan') {
  fs.mkdirSync(dir, {recursive: true});
  writeJson(path.join(dir, 'manifest.json'), plan(value));
} else {
  const manifest = loadPlan(dir);
  const target = Number(value);
  if (['search', 'evaluate'].includes(command) && !cases.includes(target)) throw Error('Expected target 1–5');
  if (command === 'search') writeJson(path.join(dir, `selection-${target}.json`), selectTarget(manifest, target));
  else if (command === 'freeze') writeJson(path.join(dir, 'frozen.json'), freeze(manifest, dir));
  else {
    const frozen = readJson(path.join(dir, 'frozen.json'));
    if (command === 'evaluate') writeJson(path.join(dir, `evaluation-${target}.json`), scoreTarget(manifest, frozen, target));
    else if (command === 'report') report(manifest, frozen, dir);
    else throw Error(`Unknown command ${command}`);
  }
}
