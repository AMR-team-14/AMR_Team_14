"""Fit a score and rejection model, then freeze the variant using validation only."""
import json
import os
from pathlib import Path
from time import perf_counter

import joblib
import numpy as np
from sklearn.ensemble import ExtraTreesRegressor

OUT = Path(os.environ.get("AMR_OUT", "benchmark-output"))


def load(name):
    return json.loads((OUT / name).read_text())


def write(name, data):
    (OUT / name).write_text(json.dumps(data, allow_nan=False, indent=2) + "\n")


def matrix(rows):
    return np.asarray([z["x"] for z in rows], dtype=np.float32)


def predict(model, rows):
    x = matrix(rows)
    if model["archive"] is not None:
        signal = np.zeros(len(rows))
        mask = x[:, 0] == 1
        if mask.any():
            signal[mask] = model["archive"].predict(x[mask])
        x = np.column_stack((x, signal))
    return model["cost"].predict(x), model["risk"].predict(x)


def use_model(model, rows):
    cost, risk = predict(model, rows)
    scales = np.asarray([model["scale"][z["c"]] for z in rows])
    return cost + model["risk_weight"] * scales * risk


def tree(depth, leaf, *, n=200):
    return ExtraTreesRegressor(
        n_estimators=n, max_depth=depth, min_samples_leaf=leaf, random_state=4042, n_jobs=2,
    )


def train(rows, labels, old, *, depth, leaf, archive):
    good = np.asarray([labels[z["id"]]["cost"] is not None for z in rows])
    if len({z["c"] for z, valid in zip(rows, good) if valid}) != 5:
        raise RuntimeError("Every Case must contribute valid cost labels")
    x = matrix(rows)
    cases = np.asarray([z["c"] for z in rows])
    ref_model = None
    if archive:
        current = {z["id"] for z in rows}
        old = [z for z in old if z["id"] not in current]
        if not old:
            raise RuntimeError("No independent legacy rows")
        ref_model = tree(12, 8).fit(matrix(old), [z["cost"] for z in old])
        signal = np.zeros(len(rows))
        mask = cases == 1
        signal[mask] = ref_model.predict(x[mask])
        x = np.column_stack((x, signal))
    y_cost = [labels[z["id"]]["cost"] for z, valid in zip(rows, good) if valid]
    y_risk = [labels[z["id"]]["rejected"] / 32 for z in rows]
    weights = np.asarray([1 / np.count_nonzero(cases[good] == c) for c in cases[good]])
    cost = tree(depth, leaf).fit(x[good], y_cost, sample_weight=weights)
    risk = tree(depth, leaf, n=100).fit(x, y_risk)
    return {"cost": cost, "risk": risk, "archive": ref_model,
            "legacy_training_rows": len(old) if archive else 0}


def metrics(ranked, cost_forecast, rows, labels, risk=None, block_size=500):
    gold = [labels[z["id"]] for z in rows]
    good = [i for i, s in enumerate(gold) if s["cost"] is not None]
    if not good:
        raise RuntimeError("No feasible official reference")
    true_rank = sorted(good, key=lambda i: (gold[i]["cost"], rows[i]["id"]))
    shortlist = list(ranked)[:10]
    selected = shortlist[0] if shortlist else None
    evaluable = [i for i in good if cost_forecast[i] is not None]
    scores = [gold[i]["cost"] for i in true_rank]
    err = [abs(float(cost_forecast[i])-gold[i]["cost"]) for i in evaluable]
    pick = gold[selected] if selected is not None else None
    return {
        "cost_mae": float(np.mean(err)) if err else None,
        "cost_mae_coverage": len(err),
        "top10_hits": len(set(shortlist) & set(true_rank[:10])),
        "gold_feasible": len(good),
        "selected_cost": pick["cost"] if pick else None,
        "selected_rejections": pick["rejected"] if pick else None,
        "best_cost": scores[0],
        "regret_pct": (pick["cost"]/scores[0]-1)*100 if pick and pick["cost"] is not None else None,
        "reject_fraction_mae": float(np.mean(np.abs(risk-np.array([z["rejected"] for z in gold])/block_size)))
        if risk is not None else None,
    }


def by_validation(model, sample, labels):
    output = []
    for c, block in sample.items():
        rows = block["sets"]["val"]
        forecast, risk = predict(model, rows)
        rank = np.argsort(forecast + model["risk_weight"] * model["scale"][c] * risk, kind="stable")
        output.append(metrics(rank, forecast, rows, labels, risk, block_size=128))
    return output


def criterion(scores):
    # Prefer top-ranked feasible recommendations, then their relative cost regret.
    return (sum(s["regret_pct"] is None for s in scores),
            sum(s["regret_pct"] or 0.0 for s in scores),
            -sum(s["top10_hits"] for s in scores))


def rank_key(i, forecast, rows):
    return forecast[i], rows[i]["id"]


def label_index(block):
    return {s["id"]: s for p in sorted(OUT.glob("score-*.json")) for s in load(p.name) if s["block"] == block}


def main():
    import argparse
    p = argparse.ArgumentParser()
    p.add_argument("--small-train", type=int, default=1000)
    args = p.parse_args()
    sample = {i: load(f"sample-{i}.json") for i in range(1,6)}
    owner = {}
    for case in sample.values():
        for split, rows in case["sets"].items():
            for z in rows:
                if owner.setdefault(z["shape"],split) != split:
                    raise RuntimeError("Tree group leaked between partitions")
    train_labels, val_labels, test_labels, quick = map(label_index, ("train","val","test","test5"))
    olds = sum([s["oldTrain"] for s in sample.values()], [])
    scales = {c: float(np.median([val_labels[z["id"]]["cost"] for z in s["sets"]["val"]
                                   if val_labels[z["id"]]["cost"] is not None])) for c,s in sample.items()}
    variants, configs, models = {}, {}, {}
    for name, count, archive in [("small", args.small_train, False),("full", None, False),("full_legacy", None, True)]:
        rows = sum([s["sets"]["train"][:count] for s in sample.values()], [])
        trials = []
        for depth, leaf in [(8,5),(8,15),(12,5),(12,15)]:
            model = train(rows, train_labels, olds, depth=depth, leaf=leaf, archive=archive)
            model["scale"] = scales
            for penalty in [0, .25, 1, 4]:
                model["risk_weight"] = penalty
                scores = by_validation(model,sample,val_labels)
                trials.append((criterion(scores), depth, leaf, penalty, scores, model.copy()))
        chosen = min(trials, key=lambda row: row[0])
        _, depth, leaf, penalty, val_result, model = chosen
        configs[name] = {"depth": depth, "leaf": leaf, "risk_weight": penalty, "train_rows": len(rows),
                         "legacy_training_rows": model["legacy_training_rows"], "validation": val_result}
        models[name] = model
    best = min(models,key=lambda name:criterion(configs[name]["validation"]))
    joblib.dump(models[best], OUT / "selected.joblib", compress=3)
    for c, s in sample.items():
        rows = s["sets"]["test"]
        result = {}
        for name, model in models.items():
            t = perf_counter()
            cost, risk = predict(model,rows)
            rank = np.argsort(cost+model["risk_weight"]*model["scale"][c]*risk,kind="stable")
            elapsed = perf_counter()-t
            result[name] = metrics(rank,cost,rows,test_labels,risk)
            result[name]["batch_seconds"] = elapsed
        values = [quick[z["id"]]["cost"] for z in rows]
        rank = sorted([i for i,v in enumerate(values) if v is not None],key=lambda i:rank_key(i,values,rows))
        result["five_seed"] = metrics(rank,values,rows,test_labels)
        common_rows = [i for i,z in enumerate(rows) if values[i] is not None and test_labels[z["id"]]["cost"] is not None]
        for name, model in models.items():
            cost,_ = predict(model,rows)
            result[name]["paired_mae_vs_five"] = float(np.mean([abs(cost[i]-test_labels[rows[i]["id"]]["cost"])
                                                              for i in common_rows])) if common_rows else None
        result["five_seed"]["evaluation_cpu_seconds"] = sum(quick[z["id"]]["ms"] for z in rows)/1000
        result["500_seed_reference"] = {"evaluation_cpu_seconds":sum(test_labels[z["id"]]["ms"] for z in rows)/1000}
        variants[c] = result
    write("metrics.json",{"selected":best,"configs":configs,"cases":variants})


if __name__ == "__main__":
    main()
