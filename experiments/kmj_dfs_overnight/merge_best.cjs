const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const artifactsDir = process.argv[2] || 'artifacts';
const bestDir = path.join('experiments', 'kmj_dfs_overnight', 'best');
const summaryLines = ['| Case | Before (11..15) | After (11..15) | Gain | 1..500 (DQ) | Status |', '|---|---:|---:|---:|---|---|'];

function evalScore(caseId, csvPath, firstSeed, count) {
  const out = execFileSync('node', ['simulator/score.cjs', String(caseId), csvPath, String(firstSeed), String(count)], { encoding: 'utf8' });
  return JSON.parse(out.trim());
}

function walkCsvs(dir, out = []) {
  if (!fs.existsSync(dir)) return out;
  for (const ent of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, ent.name);
    if (ent.isDirectory()) walkCsvs(p, out);
    else if (ent.isFile() && ent.name.endsWith('.csv')) out.push(p);
  }
  return out;
}

const candFiles = walkCsvs(artifactsDir);
let anyImproved = false;

for (let c = 1; c <= 5; c++) {
  const bestPath = path.join(bestDir, `lb_c${c}.csv`);
  const base11 = evalScore(c, bestPath, 11, 5);
  let bestScore = base11.rejected.length === 0 ? base11.pooled_cost : 999999;
  let winnerPath = null;

  for (const f of candFiles) {
    if (!path.basename(f).startsWith(`c${c}_`)) continue;
    try {
      const r11 = evalScore(c, f, 11, 5);
      if (r11.rejected.length > 0 || r11.pooled_cost == null) continue;
      if (r11.pooled_cost < bestScore - 1e-6) {
        const r500 = evalScore(c, f, 1, 500);
        if (r500.rejected.length === 0) {
          bestScore = r11.pooled_cost;
          winnerPath = f;
        }
      }
    } catch (_) {}
  }

  if (winnerPath) {
    fs.copyFileSync(winnerPath, bestPath);
    anyImproved = true;
  }
  const final11 = evalScore(c, bestPath, 11, 5);
  const final500 = evalScore(c, bestPath, 1, 500);
  const gain = (final11.pooled_cost - base11.pooled_cost).toFixed(4);
  const status = winnerPath ? '**NEW RECORD**' : 'unchanged';
  summaryLines.push(`| Case ${c} | ${base11.pooled_cost} | ${final11.pooled_cost} | ${gain} | ${final500.pooled_cost} (${final500.rejected.length}) | ${status} |`);
}

fs.writeFileSync(path.join('experiments', 'kmj_dfs_overnight', 'ROUND_SUMMARY.md'), summaryLines.join('\n') + '\n');
console.log(summaryLines.join('\n'));
console.log(`anyImproved=${anyImproved}`);
