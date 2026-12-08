import os
import csv
import numpy as np
from scipy.stats import spearmanr
from sklearn.model_selection import KFold
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.linear_model import Ridge
from sklearn.ensemble import HistGradientBoostingRegressor, RandomForestRegressor

BASE_DIR = os.path.dirname(os.path.abspath(__file__))

FEATURES = [
    'sum_fd', 'sum_empty_lp', 'urg_access', 'urg_loaded',
    'cross_loaded', 'cross_empty', 'max_junc_load', 'sink_ret_dist',
    'mean_sp', 'std_sp', 'p90_sp', 'asym_mean'
]

def load_dataset(path):
    rows = []
    with open(path, 'r', encoding='utf-8') as f:
        reader = csv.DictReader(f)
        for r in reader:
            if int(r['dq30']) == 1 or float(r['cost_30']) > 900000:
                continue
            rows.append(r)
    X = np.array([[float(r[k]) for k in FEATURES] for r in rows])
    y30 = np.array([float(r['cost_30']) for r in rows])
    y15 = np.array([float(r['cost_11_15']) for r in rows])
    return X, y30, y15

def eval_ranker(name, pred_scores, y_true):
    N = len(y_true)
    rho, _ = spearmanr(pred_scores, y_true)
    # True top-20 & top-50 indices (lowest cost)
    true_order = np.argsort(y_true)
    true_top20 = set(true_order[:20])
    true_top50 = set(true_order[:50])
    true_best = y_true[true_order[0]]

    pred_order = np.argsort(pred_scores)
    k10pct = max(10, int(round(0.10 * N)))
    k20pct = max(20, int(round(0.20 * N)))

    sel10 = set(pred_order[:k10pct])
    sel20 = set(pred_order[:k20pct])

    rec20_at_10pct = len(sel10 & true_top20) / 20.0 * 100.0
    rec50_at_10pct = len(sel10 & true_top50) / 50.0 * 100.0
    rec20_at_20pct = len(sel20 & true_top20) / 20.0 * 100.0

    best_found_10pct = float(np.min(y_true[pred_order[:k10pct]]))
    best_found_5pct  = float(np.min(y_true[pred_order[:max(5, int(round(0.05 * N)))]]))

    return {
        'model': name,
        'spearman': round(float(rho), 4),
        'rec20_10pct': round(rec20_at_10pct, 1),
        'rec50_10pct': round(rec50_at_10pct, 1),
        'rec20_20pct': round(rec20_at_20pct, 1),
        'best_at_5pct': round(best_found_5pct, 4),
        'best_at_10pct': round(best_found_10pct, 4),
        'true_best': round(float(true_best), 4),
        'gap_at_10pct': round(best_found_10pct - float(true_best), 4),
    }

def run_cv(case_num, path, target_col='y30'):
    X, y30, y15 = load_dataset(path)
    y = y30 if target_col == 'y30' else y15
    N = len(y)

    # Baselines (no training needed)
    sum_fd = X[:, FEATURES.index('sum_fd')]
    urg_acc = X[:, FEATURES.index('urg_access')]
    analyt = sum_fd + 2.5 * urg_acc

    kf = KFold(n_splits=5, shuffle=True, random_state=42)
    oof_ridge = np.zeros(N)
    oof_gbdt = np.zeros(N)
    oof_rf = np.zeros(N)

    for tr, va in kf.split(X):
        m_ridge = make_pipeline(StandardScaler(), Ridge(alpha=10.0))
        m_ridge.fit(X[tr], y[tr])
        oof_ridge[va] = m_ridge.predict(X[va])

        m_gbdt = HistGradientBoostingRegressor(max_iter=150, max_depth=4, learning_rate=0.06, random_state=42)
        m_gbdt.fit(X[tr], y[tr])
        oof_gbdt[va] = m_gbdt.predict(X[va])

        m_rf = RandomForestRegressor(n_estimators=150, max_depth=8, n_jobs=-1, random_state=42)
        m_rf.fit(X[tr], y[tr])
        oof_rf[va] = m_rf.predict(X[va])

    # Feature importance from full RF
    rf_full = RandomForestRegressor(n_estimators=200, max_depth=8, n_jobs=-1, random_state=42)
    rf_full.fit(X, y)
    imp = sorted(zip(FEATURES, rf_full.feature_importances_), key=lambda t: -t[1])

    results = [
        eval_ranker('Baseline: sum_fd', sum_fd, y),
        eval_ranker('Analytical: sum_fd+2.5*urg', analyt, y),
        eval_ranker('ML: Ridge (5-Fold OOS)', oof_ridge, y),
        eval_ranker('ML: GBDT (5-Fold OOS)', oof_gbdt, y),
        eval_ranker('ML: RandomForest (5-Fold OOS)', oof_rf, y),
    ]
    print(f"\n=== Case {case_num} (N={N} valid SCCs, target={target_col}) ===")
    for r in results:
        print(r)
    print("Top Features:", [(k, round(float(v), 4)) for k, v in imp[:6]])
    return results, imp, N

if __name__ == '__main__':
    r2, imp2, n2 = run_cv(2, os.path.join(BASE_DIR, 'dataset_c2.csv'), 'y30')
    r5, imp5, n5 = run_cv(5, os.path.join(BASE_DIR, 'dataset_c5.csv'), 'y30')
