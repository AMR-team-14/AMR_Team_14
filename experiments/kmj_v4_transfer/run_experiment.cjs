'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {
  SimPool,
  inputs,
  parseCsv,
  formatCsv,
  extractPhysics,
  estimatePhysicsFleet,
  transferTree
} = require('./lib_transfer.cjs');

const range = (a, b) => Array.from({ length: b - a + 1 }, (_, i) => a + i);

async function microCalibrate(pool, caseIdx, initSpec, phys, budget = 40) {
  const tuneSeeds = range(1, 30);
  let bestSpec = JSON.parse(JSON.stringify(initSpec));
  let bestRes = await pool.evaluate(caseIdx, formatCsv(bestSpec), tuneSeeds);
  let bestScore = bestRes.pooled_cost ?? 1e12;
  let evals = 1;

  // Step 1: Fleet +/- 2 local check (up to 4 evals)
  const baseFleet = bestSpec.fleet;
  const fleetCandidates = [baseFleet - 2, baseFleet - 1, baseFleet + 1, baseFleet + 2].filter(
    (f) => f >= phys.p.nMin && f <= phys.p.nMax
  );
  for (const f of fleetCandidates) {
    if (evals >= budget) break;
    const cand = JSON.parse(JSON.stringify(bestSpec));
    cand.fleet = f;
    const res = await pool.evaluate(caseIdx, formatCsv(cand), tuneSeeds);
    evals++;
    if (res.pooled_cost !== null && res.pooled_cost < bestScore) {
      bestScore = res.pooled_cost;
      bestSpec = cand;
    }
  }

  // Step 2: 1D coordinate sweeps on active thresholds (de, dl, w, qo) within remaining budget
  const tunableIdx = bestSpec.nodes
    .map((n, idx) => ({ n, idx }))
    .filter(({ n }) => n.f !== 'urg')
    .map(({ idx }) => idx);

  const multipliers = [0.65, 0.8, 0.9, 1.1, 1.25, 1.5];
  for (let pass = 0; pass < 2 && evals < budget; pass++) {
    for (const idx of tunableIdx) {
      if (evals >= budget) break;
      const node = bestSpec.nodes[idx];
      let cands = [];
      if (node.f === 'qo') {
        cands = [1, 2, 3, 4].filter((v) => v !== node.th);
      } else if (node.f === 'w' && node.th <= 0.005) {
        cands = [0.0005, 0.001, 0.002, 0.01, 0.03].filter((v) => Math.abs(v - node.th) > 1e-6);
      } else {
        cands = multipliers.map((m) => Number((node.th * m).toFixed(4)));
      }
      for (const val of cands) {
        if (evals >= budget) break;
        const cand = JSON.parse(JSON.stringify(bestSpec));
        cand.nodes[idx].th = val;
        const res = await pool.evaluate(caseIdx, formatCsv(cand), tuneSeeds);
        evals++;
        if (res.pooled_cost !== null && res.pooled_cost < bestScore) {
          bestScore = res.pooled_cost;
          bestSpec = cand;
        }
      }
    }
  }

  return { spec: bestSpec, evals, tuneScore: bestScore };
}

async function main() {
  const pool = new SimPool(10);
  const outDir = __dirname;
  const ansDir = path.join(outDir, 'answers');
  fs.mkdirSync(ansDir, { recursive: true });

  const seeds500 = range(1, 500);
  const seedsOOS = range(5001, 5500);

  // Load our own KMJ-1127-V3 baselines
  const v3Specs = {};
  const v3Phys = {};
  const v3Baselines = {};
  for (let c = 1; c <= 5; c++) {
    const csvText = fs.readFileSync(path.resolve(outDir, `../case${c}/KMJ-1127-V3-C${c}/answer.csv`), 'utf8');
    v3Specs[c] = parseCsv(csvText);
    v3Phys[c] = extractPhysics(c, v3Specs[c].dir);
    const r500 = await pool.evaluate(c, csvText, seeds500);
    const rOOS = await pool.evaluate(c, csvText, seedsOOS);
    v3Baselines[c] = { s500: r500.pooled_cost, oos: rOOS.pooled_cost, fleet: v3Specs[c].fleet };
    console.log(`[Baseline V3 C${c}] fleet=${v3Specs[c].fleet} s500=${r500.pooled_cost} oos=${rOOS.pooled_cost}`);
  }

  // Default baseline directions from inputs.json (for Step 0 raw direction check)
  const baseDirs = {};
  for (let c = 1; c <= 5; c++) {
    baseDirs[c] = parseCsv(inputs[c - 1].csv).dir;
  }

  // =========================================================================
  // PART 1: Ablation Waterfall (Source = KMJ-1127-V3-C2 -> Target C1..C5)
  // =========================================================================
  console.log('\n=== PART 1: Case 2 Transfer Ablation Waterfall ===');
  const ablationRows = [];
  const srcC2 = v3Specs[2];
  const physC2 = v3Phys[2];

  for (let tgt = 1; tgt <= 5; tgt++) {
    const tgtPhys = v3Phys[tgt];
    const tgtKnownDir = v3Specs[tgt].dir;
    const tgtKnownFleet = v3Specs[tgt].fleet;
    const estFleet = estimatePhysicsFleet(physC2, srcC2.fleet, tgtPhys);

    const configs = [
      {
        step: 'A0_raw_copy_baseDir',
        dir: baseDirs[tgt],
        fleet: srcC2.fleet,
        nodes: transferTree(srcC2, physC2, tgtPhys, 'raw')
      },
      {
        step: 'A1_dir_fix_only',
        dir: tgtKnownDir,
        fleet: srcC2.fleet,
        nodes: transferTree(srcC2, physC2, tgtPhys, 'raw')
      },
      {
        step: 'A2_dir_and_fleet_fix',
        dir: tgtKnownDir,
        fleet: tgtKnownFleet,
        nodes: transferTree(srcC2, physC2, tgtPhys, 'raw')
      },
      {
        step: 'A3_stat_norm_knownFleet',
        dir: tgtKnownDir,
        fleet: tgtKnownFleet,
        nodes: transferTree(srcC2, physC2, tgtPhys, 'stat_norm')
      },
      {
        step: 'A4_physics_zeroShot_estFleet',
        dir: tgtKnownDir,
        fleet: estFleet,
        nodes: transferTree(srcC2, physC2, tgtPhys, 'physics_norm')
      },
      {
        step: 'A4b_physics_knownFleet',
        dir: tgtKnownDir,
        fleet: tgtKnownFleet,
        nodes: transferTree(srcC2, physC2, tgtPhys, 'physics_norm')
      }
    ];

    let zeroShotSpec = null;
    for (const cfg of configs) {
      const spec = { dir: cfg.dir, fleet: cfg.fleet, nodes: cfg.nodes };
      if (cfg.step === 'A4_physics_zeroShot_estFleet') zeroShotSpec = spec;
      const csv = formatCsv(spec);
      const r500 = await pool.evaluate(tgt, csv, seeds500);
      const rOOS = await pool.evaluate(tgt, csv, seedsOOS);
      const base500 = v3Baselines[tgt].s500;
      const gapPct = r500.pooled_cost !== null ? (((r500.pooled_cost - base500) / base500) * 100).toFixed(2) : 'DQ';
      ablationRows.push({
        source: 'C2',
        target: `C${tgt}`,
        step: cfg.step,
        fleet: cfg.fleet,
        est_fleet: estFleet,
        s500: r500.pooled_cost ?? 'DQ',
        dq500: r500.rejected_count ?? r500.rejected?.length ?? 0,
        oos: rOOS.pooled_cost ?? 'DQ',
        dqOOS: rOOS.rejected_count ?? rOOS.rejected?.length ?? 0,
        gap_vs_v3_pct: gapPct,
        evals: 0
      });
      console.log(`C2->C${tgt} [${cfg.step}] fleet=${cfg.fleet} s500=${r500.pooled_cost ?? 'DQ'}(dq=${r500.rejected_count ?? 0}) oos=${rOOS.pooled_cost ?? 'DQ'} gap=${gapPct}%`);
    }

    // A5: Fast Micro-Calibration (40 evals) starting from A4 zero-shot
    const cal = await microCalibrate(pool, tgt, zeroShotSpec, tgtPhys, 40);
    const calCsv = formatCsv(cal.spec);
    fs.writeFileSync(path.join(ansDir, `c2_to_c${tgt}_micro40.csv`), calCsv);
    const r500 = await pool.evaluate(tgt, calCsv, seeds500);
    const rOOS = await pool.evaluate(tgt, calCsv, seedsOOS);
    const base500 = v3Baselines[tgt].s500;
    const gapPct = r500.pooled_cost !== null ? (((r500.pooled_cost - base500) / base500) * 100).toFixed(2) : 'DQ';
    ablationRows.push({
      source: 'C2',
      target: `C${tgt}`,
      step: 'A5_microCal_40evals',
      fleet: cal.spec.fleet,
      est_fleet: estFleet,
      s500: r500.pooled_cost ?? 'DQ',
      dq500: r500.rejected_count ?? 0,
      oos: rOOS.pooled_cost ?? 'DQ',
      dqOOS: rOOS.rejected_count ?? 0,
      gap_vs_v3_pct: gapPct,
      evals: cal.evals
    });
    console.log(`C2->C${tgt} [A5_microCal_40evals] fleet=${cal.spec.fleet} s500=${r500.pooled_cost ?? 'DQ'} oos=${rOOS.pooled_cost ?? 'DQ'} gap=${gapPct}%`);
  }

  // =========================================================================
  // PART 2: Dual-Regime Source (KMJ-1127-V3-C3, w-root 9-node) Transfer 1..5
  // =========================================================================
  console.log('\n=== PART 2: Dual-Regime (C3 w-root) Zero-Shot & Micro-Cal Transfer ===');
  const dualRows = [];
  const srcC3 = v3Specs[3];
  const physC3 = v3Phys[3];

  for (let tgt = 1; tgt <= 5; tgt++) {
    const tgtPhys = v3Phys[tgt];
    const tgtKnownDir = v3Specs[tgt].dir;
    const tgtKnownFleet = v3Specs[tgt].fleet;
    const estFleet = estimatePhysicsFleet(physC3, srcC3.fleet, tgtPhys);

    const modes = [
      { mode: 'raw_knownFleet', fleet: tgtKnownFleet, tMode: 'raw' },
      { mode: 'stat_norm_knownFleet', fleet: tgtKnownFleet, tMode: 'stat_norm' },
      { mode: 'physics_zeroShot_estFleet', fleet: estFleet, tMode: 'physics_norm' },
      { mode: 'physics_knownFleet', fleet: tgtKnownFleet, tMode: 'physics_norm' }
    ];

    let zeroShotSpec = null;
    for (const m of modes) {
      const spec = {
        dir: tgtKnownDir,
        fleet: m.fleet,
        nodes: transferTree(srcC3, physC3, tgtPhys, m.tMode)
      };
      if (m.mode === 'physics_zeroShot_estFleet') zeroShotSpec = spec;
      const csv = formatCsv(spec);
      if (m.mode === 'physics_zeroShot_estFleet') {
        fs.writeFileSync(path.join(ansDir, `c3_to_c${tgt}_physics_zeroshot.csv`), csv);
      }
      const r500 = await pool.evaluate(tgt, csv, seeds500);
      const rOOS = await pool.evaluate(tgt, csv, seedsOOS);
      const base500 = v3Baselines[tgt].s500;
      const gapPct = r500.pooled_cost !== null ? (((r500.pooled_cost - base500) / base500) * 100).toFixed(2) : 'DQ';
      dualRows.push({
        source: 'C3_DualRegime',
        target: `C${tgt}`,
        mode: m.mode,
        fleet: m.fleet,
        est_fleet: estFleet,
        s500: r500.pooled_cost ?? 'DQ',
        dq500: r500.rejected_count ?? 0,
        oos: rOOS.pooled_cost ?? 'DQ',
        dqOOS: rOOS.rejected_count ?? 0,
        gap_vs_v3_pct: gapPct,
        evals: 0
      });
      console.log(`C3->C${tgt} [${m.mode}] fleet=${m.fleet} s500=${r500.pooled_cost ?? 'DQ'}(dq=${r500.rejected_count ?? 0}) oos=${rOOS.pooled_cost ?? 'DQ'} gap=${gapPct}%`);
    }

    const cal = await microCalibrate(pool, tgt, zeroShotSpec, tgtPhys, 40);
    const calCsv = formatCsv(cal.spec);
    fs.writeFileSync(path.join(ansDir, `c3_to_c${tgt}_micro40.csv`), calCsv);
    const r500 = await pool.evaluate(tgt, calCsv, seeds500);
    const rOOS = await pool.evaluate(tgt, calCsv, seedsOOS);
    const base500 = v3Baselines[tgt].s500;
    const gapPct = r500.pooled_cost !== null ? (((r500.pooled_cost - base500) / base500) * 100).toFixed(2) : 'DQ';
    dualRows.push({
      source: 'C3_DualRegime',
      target: `C${tgt}`,
      mode: 'microCal_40evals',
      fleet: cal.spec.fleet,
      est_fleet: estFleet,
      s500: r500.pooled_cost ?? 'DQ',
      dq500: r500.rejected_count ?? 0,
      oos: rOOS.pooled_cost ?? 'DQ',
      dqOOS: rOOS.rejected_count ?? 0,
      gap_vs_v3_pct: gapPct,
      evals: cal.evals
    });
    console.log(`C3->C${tgt} [microCal_40evals] fleet=${cal.spec.fleet} s500=${r500.pooled_cost ?? 'DQ'} oos=${rOOS.pooled_cost ?? 'DQ'} gap=${gapPct}%`);
  }

  const writeCsv = (filename, rows) => {
    const keys = Object.keys(rows[0]);
    const lines = [keys.join(','), ...rows.map((r) => keys.map((k) => r[k]).join(','))];
    fs.writeFileSync(path.join(outDir, filename), lines.join('\n') + '\n');
  };
  writeCsv('ablation_c2_transfer.csv', ablationRows);
  writeCsv('dual_regime_c3_transfer.csv', dualRows);
  fs.writeFileSync(path.join(outDir, 'summary.json'), JSON.stringify({ v3Baselines, ablationRows, dualRows }, null, 2));

  pool.close();
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
