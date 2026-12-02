"""Compare optimizer evaluators under the same unique-candidate budget."""
import argparse
import json
import subprocess
from pathlib import Path
from time import perf_counter

import joblib

from fit import OUT, load, use_model, write

NODE = Path(__file__).with_name("benchmark.cjs")


def node(mode, data, *args):
    result = subprocess.run(
        ["node", str(NODE), mode, *args], input=json.dumps(data), capture_output=True, text=True,
        check=False,
    )
    if result.returncode:
        raise RuntimeError(result.stderr)
    return json.loads(result.stdout)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("case", type=int)
    p.add_argument("origin", type=int)
    p.add_argument("method", choices=["ml","search5","search500"])
    p.add_argument("--rounds", type=int, default=10)
    a = p.parse_args()
    sample = load(f"sample-{a.case}.json")
    parents = [sample["starts"][a.origin]]
    used = set(sample["blocked"])
    for split in sample["sets"].values():
        used.update(z["id"] for z in split)
    used.update(z["id"] for z in sample["starts"])
    finalists = []
    model = joblib.load(OUT/"selected.joblib") if a.method=="ml" else None
    start = perf_counter()
    for r in range(a.rounds):
        proposals = node("propose", dict(parents=parents, used=sorted(used), dirs=sample["dirs"],
                                        case=a.case, round=r, origin=a.origin))
        used.update(z["id"] for z in proposals)
        if model is not None:
            scores = [float(s) for s in use_model(model, proposals)]
        else:
            scores = [z["cost"] for z in node("evaluate", proposals, a.method)]
        finalists.extend((score,z) for score,z in zip(scores,proposals) if score is not None)
        finalists.sort(key=lambda item:(item[0],item[1]["id"]))
        if finalists:
            parents = [z for _,z in finalists[:4]]
        print(f"Case {a.case} {a.origin} {a.method}: {(r+1)*20} candidates",flush=True)
    write(f"search-{a.case}-{a.origin}-{a.method}.json",{
        "case":a.case,"origin":a.origin,"method":a.method,"start_id":sample["starts"][a.origin]["id"],
        "candidate_count":20*a.rounds,"seconds":perf_counter()-start,
        "simulations":a.rounds*20*{"ml":0,"search5":5,"search500":500}[a.method],
        "top":[dict(id=z["id"],c=z["c"],text=z["text"],selection_cost=s) for s,z in finalists[:3]],
    })


if __name__ == "__main__":
    main()
