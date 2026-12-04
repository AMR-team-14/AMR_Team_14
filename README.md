# 물류관리 팀 프로젝트

**[실험 종합 보고서](https://amr-team-14.github.io/AMR_Team_14/report/)** · [보고서 원본](docs/report/index.html)

공통 평가기로 답안을 비교하고, 팀 대표 답안과 장승민의 실험 코드·결과를 이 브랜치에 모은다.

- [Case 1 원본 실험](experiments/case1/original/JSM/) · [5개 케이스 실험 기록](experiments/common/five-case/)
- [실험 D 코드](experiments/common/five-case/reports/expD-structure-transfer/) · [실험 D 실행 결과](experiments/common/five-case/reports/expD-structure-transfer/results/)
- [머신러닝 대리모델 코드](experiments/ml-surrogate/) · [벤치마크 결과](experiments/ml-surrogate/results/)

| 경로 | 내용 |
|---|---|
| [simulator/](simulator/) | 공통 평가기, 고정 케이스 입력, 기준 점수 |
| [실험 요구사항](simulator/spec/REQUIREMENTS.md) | 답안 형식, 케이스별 제약, 반려와 시드 기준 |
| [experiments/](experiments/) | 케이스별 색인(index.csv), 결론(insights.md), 대표 답안(best-answer.csv) |
| [제출 횟수 요약](experiments/submission-summary.csv) | 공식 제출 기록을 확인한 팀원별 합계 |
| [legacy/](legacy/) | 기존 평가기, 체크포인트, 기술 보고서 |

## 실행

저장소 루트에서 Node.js로 채점한다. 예를 들어 Case 2의 대표 답안을 팀 공통 시드 1~500으로 평가하려면 다음을 실행한다.

~~~sh
node simulator/score.cjs 2 experiments/case2/best-answer.csv 1 500 --trace
~~~

중간 탐색에는 필요한 개수만큼 시드 1~N을 쓴다. 새 결과를 공유할 때는 개인 브랜치에 조건·답안·결과를 커밋하고, 해당 케이스의 색인에 결과 요약과 고정 링크를 올린다. 기존 채점 기록과 공통 평가기 점수는 실행 방식과 시드 범위를 보고 비교한다.

## 배차 트리 시각화

[Case 1~5 배차 트리 뷰어 바로 열기](https://amr-team-14.github.io/AMR_Team_14/tree-viewer/)

케이스별 대표 답안과 내 CSV의 트리를 볼 수 있다. 파일은 브라우저에서만 읽는다. 오프라인에서는 [뷰어 HTML](viewer/index.html)을 내려받아 연다.

대표 답안이나 명세가 바뀌면 `node viewer/refresh-presets.cjs`로 내장 데이터를 갱신하고, 갱신한 HTML을 Pages 배포 경로인 jsm의 `docs/tree-viewer/index.html`에도 반영한다.
