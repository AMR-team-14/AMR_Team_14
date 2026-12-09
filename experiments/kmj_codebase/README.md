# KMJ 전체 소스코드·답안·발표자료 아카이브 (`experiments/kmj_codebase/`)

팀원들이 `kmj` 브랜치에서 **C++20 최적화 엔진·실험 코드·답안 CSV·로그·최종 발표자료**를 한눈에 직접 확인하고 재현할 수 있도록 전체 작업물을 정리한 디렉터리입니다.

---

## 1. 디렉터리 구성

```text
experiments/kmj_codebase/
├── build.ps1                          # 9개 C++20(+OpenMP) 타겟 일괄 빌드 스크립트
├── src/
│   ├── common/                        # 공용 시뮬레이터·그래프·I/O 코어 헤더 (7개)
│   │   ├── types.hpp                  # 케이스/트리/시뮬레이션 기본 구조체
│   │   ├── json_parser.hpp            # 경량 JSON DOM 파서
│   │   ├── case_loader.hpp            # 케이스 JSON 로더 & 트리 정규화
│   │   ├── graph.hpp                  # 최단경로(SP), SCC 강연결 검증, 유량 대리모델
│   │   ├── simulator.hpp              # 병렬 이산사건 시뮬레이터(DES)
│   │   ├── jsim_exact.hpp             # 공식 score.cjs 100% 비트일치 C++ DES 코어
│   │   └── io.hpp                     # 답안 CSV 입출력 & 검증기
│   ├── agv_solver.cpp                 # 기본 최적화 및 답안 검증 CLI
│   ├── alternating_flow_beam_sa.cpp   # V3 강건해 엔진 (이중 유량 + Beam/SA, 1~500 시드용)
│   ├── ocba_ils_beam_v6.cpp           # V6 Macro LNS + OCBA ILS 탐색기
│   ├── leaderboard_polish_11_15.cpp   # 공개 시드(11~15) 전용 튜닝 엔진
│   ├── dfs_bnb_solo.cpp               # 깊이 4~5 순서통계량 100% Exact 하한(LB^(k)) DFS-BnB
│   ├── exp_cost_ratio_dir_11_15.cpp   # f_avg / min_f_avg 비용 교환비 4대역 dir 전수/샘플 탐색
│   ├── exp_band_polish_11_15.cpp      # 최적 밴드 조합(C2·4·5 Band1, C3 Band0) 기반 CSV 폴리싱
│   ├── exp_bottleneck_cycle_lns.cpp   # 교차로 병목 순환 LNS + 분위수 불변 트리 실험
│   └── export_dir_dataset.cpp         # GBDT dir Ranker 학습용 피처 데이터셋 추출기
├── answers/
│   ├── ans_c1.csv ~ ans_c5.csv        # KMJ-V3 강건해 (1~500 합계 4,342.19, 0 DQ)
│   └── leaderboard/lb_c1.csv ~ c5.csv # 공개 시드(11~15) 최적해 (11~15 합계 4,310.00, 0 DQ)
├── submission_csv/                    # 최종 제출용 CSV (c1.csv ~ c5.csv, lb_c*와 동일)
├── logs/                              # 주요 최적화 실행 원시 로그
└── presentation/
    ├── AMR14_인사이트_최종_v10.pptx   # 최종 인사이트 발표 PPT (8장, 300 DPI LaTeX 수식·차트)
    ├── create_insights_final_ppt.py   # 위 PPTX·차트·수식 이미지 생성 스크립트
    └── README_팀공유안내.md           # 발표자료·대본·CSV 요약 안내
```

---

## 2. 관련 문서 & 실험 리포트 (`experiments/`)

- **도메인 물리·인사이트 마스터 문서:** [`../kmj_domain_insights.md`](../kmj_domain_insights.md)
- **발표 정량 근거 요약:** [`../kmj_ppt_prepare.md`](../kmj_ppt_prepare.md)
- **8장 발표 대본 (v10 동기화):** [`../kmj_ppt_insights_script.md`](../kmj_ppt_insights_script.md)
- **비용 교환비 밴드 & Exact-LB DFS-BnB 리포트:** [`../kmj_cost_ratio_dir/REPORT.md`](../kmj_cost_ratio_dir/REPORT.md)
- **48코어 무가지치기 DFS-BnB 파이프라인:** [`../kmj_dfs_overnight/ROUND_SUMMARY.md`](../kmj_dfs_overnight/ROUND_SUMMARY.md)
- **ML 방향 Ranker (GBDT) 실험:** [`../kmj_v7_ml_dir_ranker/REPORT.md`](../kmj_v7_ml_dir_ranker/REPORT.md)

---

## 3. 공통 JS 평가기(`score.cjs`) 검증 예시

저장소 루트(`team_share/`)에서 실행합니다:

```powershell
# 강건해(ans_c1~c5) 1~500 시드 평가
node simulator/score.cjs 1 experiments/kmj_codebase/answers/ans_c1.csv 1 500 --trace

# 공개 시드(11~15)용 제출 CSV 평가
node simulator/score.cjs 2 experiments/kmj_codebase/submission_csv/c2.csv 11 5 --trace
```
