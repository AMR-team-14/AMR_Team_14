"""Evaluate and summarize the choices frozen by each search."""
import argparse
import json
import os
from pathlib import Path

from fit import OUT, load, write
from search import node


def final(c):
    sample = load(f"sample-{c}.json")
    searches = [
        load(f"search-{c}-{i}-{method}.json")
        for i in range(3) for method in ("ml","search5","search500")
    ]
    reference = sample["reference"]
    targets = {reference["id"]: reference}
    for search in searches:
        targets.update({z["id"]:z for z in search["top"]})
    result = {z["id"]:z for z in node("evaluate",list(targets.values()),"final")}
    ref = result[reference["id"]]
    for search in searches:
        for z in search["top"]:
            z["final"] = result[z["id"]]
    methods = {}
    for method in ("ml","search5","search500"):
        chosen = [s for s in searches if s["method"]==method]
        tried = [z for s in chosen for z in s["top"]]
        good = [z for z in tried if z["final"]["cost"] is not None]
        top1 = [s["top"][0]["final"] if s["top"] else None for s in chosen]
        methods[method] = {
            "best_of_finalists": min(good,key=lambda z:z["final"]["cost"]) if good else None,
            "top1_at_each_start": top1,
            "screen_seconds": sum(s["seconds"] for s in chosen),
            "screen_simulations": sum(s["simulations"] for s in chosen),
        }
    write(f"final-{c}.json",{"case":c,"reference":ref,"methods":methods,"searches":searches,"evaluated":len(result)})


def display(value):
    return "—" if value is None else f"{value:.2f}"


def summarize():
    model = load("metrics.json")
    finals = [load(f"final-{i}.json") for i in range(1,6)]
    result = {"model":model,"cases":finals,"coverage":[load(f"coverage-{i}.json") for i in range(1,6)],
              "historical_inventory":load("inventory.json")}
    write("results.json",result)
    name = model["selected"]
    lines = ["# ML 점수 및 트리 탐색 벤치마크", "", f"검증 세트에서 고른 모델 구성 **{name}**.", "",
             "## Test 후보의 공식 500시드 대비 오차", "",
             "| Case | ML MAE (공통 후보) | 5시드 MAE | ML 상위 10 적중 | 5시드 상위 10 적중 | ML 배치 초 | 5시드 평가 시간 합계(초) |",
             "|---|---:|---:|---:|---:|---:|---:|"]
    for c, scores in model["cases"].items():
        m, b = scores[name], scores["five_seed"]
        lines.append(f"| {c} | {display(m['paired_mae_vs_five'])} | {display(b['cost_mae'])} | "
                     f"{m['top10_hits']} | {b['top10_hits']} | {m['batch_seconds']:.4f} | "
                     f"{b['evaluation_cpu_seconds']:.2f} |")
    lines += ["", "## 탐색 후 새 500시드의 최저 정상 비용", "",
              "| Case | ML 탐색 (시뮬 0회) | 5시드 탐색 | 500시드 탐색 | 저장된 최선안 | 최종 평가 수 |",
              "|---|---:|---:|---:|---:|---:|"]
    for row in finals:
        costs = [(m["best_of_finalists"] or {}).get("final",{}).get("cost") for m in row["methods"].values()]
        lines.append(f"| {row['case']} | "+" | ".join(map(display,costs))+f" | "
                     f"{display(row['reference']['cost'])} | {row['evaluated']} |")
    lines += ["", "결과 JSON에 출발안별 1위, 반려 횟수, 탐색 경과시간, 학습량별 비교가 포함된다."]
    message = "\n".join(lines)+"\n"
    (OUT/"summary.md").write_text(message)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with Path(os.environ["GITHUB_STEP_SUMMARY"]).open("a") as destination:
            destination.write(message)


if __name__=="__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("case", nargs="?", type=int)
    args=parser.parse_args()
    final(args.case) if args.case else summarize()
