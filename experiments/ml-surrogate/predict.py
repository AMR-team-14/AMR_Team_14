"""Return a model score for one submission CSV without running the simulator."""
import argparse
import json
import subprocess
from pathlib import Path

import joblib

from fit import predict


def main():
    p = argparse.ArgumentParser()
    p.add_argument("model", type=Path)
    p.add_argument("case", type=int, choices=range(1,6))
    p.add_argument("answer", type=Path)
    args = p.parse_args()
    encoder = Path(__file__).with_name("benchmark.cjs")
    row = json.loads(subprocess.check_output(
        ["node", str(encoder), "encode", str(args.case)], input=args.answer.read_bytes()
    ))
    cost, risk = predict(joblib.load(args.model), [row])
    print(json.dumps(dict(expected_cost=float(cost[0]), predicted_reject_fraction=float(risk[0]))))


if __name__ == "__main__":
    main()
