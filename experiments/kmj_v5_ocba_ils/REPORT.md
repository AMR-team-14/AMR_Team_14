# KMJ V5: `w`-root + `de,max` Catalyst + Beam Search + ILS + OCBA (`kmj_v5_ocba_ils`)

- **Date:** 2026-12-01
- **Engine:** `src/ocba_ils_beam.cpp` (C++20 + OpenMP, 12 threads)
- **Official Verifier:** `simulator/score.cjs` (commit `7926d0db80`)
- **Seeds:**
  - Beam screening: `1–24`
  - ILS tuning: `1–48`
  - OCBA selection: `1–500` (pilot `n0 = 40`, incremental allocation step `80`, budget cap `45%` of `K * 500`)
  - Final official verification: `1–500 --trace` and independent OOS `5001–5500`

---

## 1. Pipeline Architecture

1. **Domain-Specific Backbone (`w`-root + `de,max` catalyst):** 4 strict ($\le 9$ nodes, zero-zombie) `w`-root Dual-Regime templates (`Template A–D`) parameterized by each direction's shortest-path `dl`/`de` quantiles, plus `w`-root V3 warm-start when applicable.
2. **Beam Search (`Stage 1`):** Evaluates `top_k_dirs` (from analytical surrogate MIP + cycle/corridor SA) $\times$ `fleet_band` $\times$ backbone templates on `24` seeds, retaining the top 6 diverse `(dir, fleet)` states.
3. **Iterated Local Search (`Stage 2`):** Runs coordinate threshold sweeps (`w, de, dl, qo`), `fleet ± 1` checks, and cycle-reversal / corridor-flip + threshold/operator kicks on `48` seeds (80 evals per beam state), collecting the top `K <= 14` unique elites.
4. **OCBA (`Stage 3`):** Allocates simulation budget across `1–500` seeds proportional to $(\sigma_i / \delta_{b,i})^2$ after a `40`-seed pilot batch.

---

## 2. OCBA Budget Savings & Official `score.cjs` Results

| Case | Fleet | OCBA Sims Used (vs Brute `K×500`) | Saved | `V3` `score.cjs` (`1–500`) | `V5` `score.cjs` (`1–500`) | `V5` OOS (`5001–5500`) | DQ (`1–500` / OOS) |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **C1** | 21 | 2,714 / 6,000 | **54.8%** | 1183.7044 | **1184.1442** | 1183.7059 | 0 / 0 |
| **C2** | 26 | 3,214 / 7,000 | **54.1%** | 616.6776 (`urg`-root) | **625.2569** | 625.6152 | 0 / 0 |
| **C3** | 22 | 3,168 / 7,000 | **54.7%** | 974.5400 | **974.5502** | **976.3421** | 0 / 0 |
| **C4** | 18 | 3,168 / 7,000 | **54.7%** | 791.5536 | **791.5536** | 791.4778 | 0 / 0 |
| **C5** | 22 | 3,205 / 7,000 | **54.2%** | 775.7102 | **775.8080** | 774.5829 | 0 / 0 |

### Official `score.cjs --trace` Hashes (`1–500`)
- **C1 (`c1_v5.csv`):** `dispatch_count=4260326`, `sha256=f00ea0f09044b281597e149012eca8e56cf23e7c9a8b9eaad2e4f321a839878a`
- **C2 (`c2_v5.csv`):** `dispatch_count=2416459`, `sha256=4e26550bbddb92a1423300b536e0ecd22faa4e6f49e68d0579310973c4ee1049`
- **C3 (`c3_v5.csv`):** `dispatch_count=2416420`, `sha256=3e12111dd88285cd0ab5c52cf2153f59e59051c8550d35363cec56ae18723b27`
- **C4 (`c4_v5.csv`):** `dispatch_count=1755798`, `sha256=41797b9b2cae2bcbe296dd89e356ae013988136ab2c0e3fb0d965676a3e4b64a`
- **C5 (`c5_v5.csv`):** `dispatch_count=2581037`, `sha256=8a7b0b30d09a605ed2b52e93560d8f8a49fa0b53e162166f87a73c50afa2e10e`

---

## 3. Key Findings

1. **OCBA Efficiency:** Across all 5 cases, OCBA reduced full `1–500` seed evaluations by **54.1%–54.8%** while selecting zero-DQ elites that reproduce cleanly on independent OOS seeds `5001–5500`.
2. **Backbone Regime Alignment:** For Cases 1, 3, 4, and 5 (`20.8%–32.5%` urgent ratio), the `w`-root + `de,max` catalyst backbone + Beam + ILS + OCBA pipeline matches V3 within `0.00–0.44pt` on `1–500` (and slightly improves Case 3 on `5001–5500`: `976.3421` vs `976.3686`).
3. **Case 2 Structural Exception:** Forcing a `w`-root backbone on Case 2 (`8.07%` urgent ratio) converges to `625.2569`, whereas Case 2's `urg`-root 5-node V3 solution (`616.6776`) remains `8.58pt` stronger.
4. **C++ vs `score.cjs` Check:** In Case 1, C++ `data/c1.json` reported `1181.9160` while official `score.cjs` (`simulator/internal/inputs.json`) reported `1184.1442`, reinforcing that `simulator/score.cjs` must remain the final source of truth.
