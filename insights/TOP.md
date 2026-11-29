# 상위권 답안 한눈에 보기

케이스별로 **대시보드(공개 시드 11–15, 리더보드 성적)** 상위와 **범용성(시드 1–500 묶음, 반려 0)** 상위를 모았다. 비용이라 낮을수록 좋다.
숫자는 팀 전체 답안을 공통 평가기(`simulator/score.cjs`)로 다시 채점한 값, 트리 그림은 팀 트리 뷰어(`docs/tree-viewer`)로 그린 것이다.
"상위권 전략"은 자동 분석 AI가 `insights/known-insights.md`에 쓰는 해석이다. Case 1은 비공개 시드로 채점하므로 범용성이 기준이다.
README의 최고 기록 표와 같은 데이터에서 만든다. 표 위 순위는 같은 점수를 하나로 묶었다.

## Case 1

### 범용성 상위 (시드 1–500) — Case 1 채점 기준

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **1180.5642** | 11–15 1185.9410 | 21 | D1 | 9 | 장승민 | jsm: experiments/case1/candidates/8e7431131490.csv |
| 2 | **1180.6962** | 11–15 1177.9655 | 21 | D1 | 9 | 박진홍 | jinhong-experiments: jinhong/answer_jinhong_submitted.csv |
| 3 | **1180.7740** | 11–15 1181.6313 | 21 | D1 | 9 | 박진홍 | jinhong-experiments: jinhong/answer_jinhong_alt.csv |

<details open><summary>1위 8e7431131490 트리 (21대, D1) · <a href="trees/case1-8e7431131490.csv">CSV</a></summary>

![Case 1 8e7431131490](trees/case1-8e7431131490.png)

<sub>1. w max 0.00174 → ≤:2 / >:3<br>2. dl min 50 → ≤:4 / >:끝<br>3. de min 65 → ≤:5 / >:6<br>4. de max 180<br>5. qo max 1 → ≤:끝 / >:7<br>6. urg min 0.5 → ≤:8 / >:끝<br>7. urg max 0.5<br>8. dl min 65 → ≤:9 / >:끝<br>9. qo max 2</sub>

</details>

<details><summary>2위 da7d865ac362 트리 (21대, D1) · <a href="trees/case1-da7d865ac362.csv">CSV</a></summary>

![Case 1 da7d865ac362](trees/case1-da7d865ac362.png)

<sub>1. w max 0.00055 → ≤:2 / >:3<br>2. dl min 50 → ≤:4 / >:끝<br>3. de min 65 → ≤:5 / >:6<br>4. de max 180<br>5. qo max 1 → ≤:끝 / >:7<br>6. urg min 0.5 → ≤:8 / >:끝<br>7. urg max 0.5<br>8. dl min 65 → ≤:9 / >:끝<br>9. qo max 2</sub>

</details>

<details><summary>3위 e4e9248a8e06 트리 (21대, D1) · <a href="trees/case1-e4e9248a8e06.csv">CSV</a></summary>

![Case 1 e4e9248a8e06](trees/case1-e4e9248a8e06.png)

<sub>1. w max 0.001 → ≤:2 / >:3<br>2. dl min 50 → ≤:4 / >:끝<br>3. de min 65 → ≤:5 / >:6<br>4. de max 180<br>5. qo max 1 → ≤:끝 / >:7<br>6. urg min 0.5 → ≤:8 / >:끝<br>7. urg max 0.5<br>8. dl min 65 → ≤:9 / >:끝<br>9. qo max 2</sub>

</details>

### 상위권 전략

- 루트 `w max 0.00174`: 막 들어온 주문과 기다린 주문을 가른다. 빈 차가 생기면 기다린 주문을 먼저 잡는다.
- 새 주문 가지: 운반 50m 이하인 짧은 주문에는 180m 넘게 떨어진 빈 차를 먼저 보낸다(가까운 차는 남겨 둔다). 운반 50m를 넘으면 가까운 차를 보낸다.
- 기다린 주문 가지: 공차 65m 이내 주문을 먼저 잡는다. 그 안에서는 출발지 대기가 1건 넘는 곳, 그다음 긴급 주문 순이다. 65m 밖이면 비긴급 → 운반 65m 이하 → 출발지 대기 2건 초과 순이다.
- 21대·D1(통로 고정). 1-500 2·3위(da7d·e4e9)는 루트 경계만 0.00055·0.001로 다른 같은 나무다. 4~10위는 같은 나무에 루트를 `w min 0.00047` 근처로 뒤집거나 좁힌 답이다.

<sub>통로: D1 `000011110000000111100000000110101`</sub>

## Case 2

리더보드 1위 기록: **613.16** (박진홍, 진홍 주말 공유 문서 11/28 16:19 제출)

### 대시보드 상위 (공개 11–15)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **613.6186** | 1–500 616.0472 | 24 | D1 | 6 | 박진홍 | jinhong-experiments: jinhong/case2/answer_case2.csv |
| 2 | **613.6203** | 1–500 615.9934 | 24 | D1 | 6 | 장승민 | jsm: experiments/case2/candidates/e11ec2f18ec8.csv |
| 3 | **613.6438** | 1–500 615.8498 | 24 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11291312 |

<details open><summary>1위 6f8788c2ef46 트리 (24대, D1) · <a href="trees/case2-6f8788c2ef46.csv">CSV</a></summary>

![Case 2 6f8788c2ef46](trees/case2-6f8788c2ef46.png)

<sub>1. w max 0.3 → ≤:2 / >:3<br>2. dl min 202.5 → ≤:끝 / >:4<br>3. dl min 227.5 → ≤:5 / >:끝<br>4. de max 20<br>5. qo min 1 → ≤:끝 / >:6<br>6. urg max 0.5</sub>

</details>

<details><summary>2위 e11ec2f18ec8 트리 (24대, D1) · <a href="trees/case2-e11ec2f18ec8.csv">CSV</a></summary>

![Case 2 e11ec2f18ec8](trees/case2-e11ec2f18ec8.png)

<sub>1. w max 0.3 → ≤:2 / >:3<br>2. dl min 202.5 → ≤:끝 / >:4<br>3. dl min 245 → ≤:5 / >:끝<br>4. de max 20<br>5. qo min 1 → ≤:끝 / >:6<br>6. urg max 0.5</sub>

</details>

<details><summary>3위 fc8d8f7e0a3e 트리 (24대, D1) · <a href="trees/case2-fc8d8f7e0a3e.csv">CSV</a></summary>

![Case 2 fc8d8f7e0a3e](trees/case2-fc8d8f7e0a3e.png)

<sub>1. qo min 1 → ≤:2 / >:3<br>2. w max 0.04 → ≤:4 / >:5<br>3. dl max 110 → ≤:끝 / >:6<br>4. urg max 0.5 → ≤:7 / >:끝<br>5. dl min 200 → ≤:끝 / >:8<br>6. urg max 0.5<br>7. dl min 216.1 → ≤:끝 / >:9<br>8. de max 225<br>9. de max 22.5</sub>

</details>

### 범용성 상위 (시드 1–500)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **603.4758** | 11–15 663.0128 | 24 | D2 | 5 | 장승민 | jsm 자동 탐색 auto-11271811 |
| 2 | **603.6104** | 11–15 663.0128 | 24 | D2 | 5 | 장승민 | jsm 자동 탐색 auto-11272014 |
| 3 | **603.6114** | 11–15 663.0128 | 24 | D2 | 5 | 장승민 | jsm 자동 탐색 auto-11271811 |

<details open><summary>1위 e6c5ff027e95 트리 (24대, D2) · <a href="trees/case2-e6c5ff027e95.csv">CSV</a></summary>

![Case 2 e6c5ff027e95](trees/case2-e6c5ff027e95.png)

<sub>1. qo max 2 → ≤:2 / >:끝<br>2. w max 0 → ≤:3 / >:끝<br>3. urg max 0.5 → ≤:4 / >:끝<br>4. dl min 205 → ≤:끝 / >:5<br>5. de max 87.5</sub>

</details>

<details><summary>2위 a08009835ea0 트리 (24대, D2) · <a href="trees/case2-a08009835ea0.csv">CSV</a></summary>

![Case 2 a08009835ea0](trees/case2-a08009835ea0.png)

<sub>1. w max 0 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:끝<br>3. dl min 25<br>4. dl min 205 → ≤:끝 / >:5<br>5. de max 72.5</sub>

</details>

<details><summary>3위 c16c605cb304 트리 (24대, D2) · <a href="trees/case2-c16c605cb304.csv">CSV</a></summary>

![Case 2 c16c605cb304](trees/case2-c16c605cb304.png)

<sub>1. w max 0.003 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:끝<br>3. dl min 25<br>4. dl min 205 → ≤:끝 / >:5<br>5. de max 85</sub>

</details>

### 상위권 전략

- 대시보드 6f87(24/D1, 6노드): 루트 `w max 0.3`으로 0.3분 넘게 기다린 주문을 먼저 잡는다.
  - 새 주문 중 운반 202.5m를 넘는 것에는 20m 넘게 떨어진 빈 차를 보낸다(바로 옆 차는 아낀다).
  - 기다린 주문은 운반 227.5m 이하 → 출발지 대기 1건 이하 → 긴급 순이다.
- 강건성 e6c5(24/D3, 5노드): 루트 `qo max 2`로 출발지에 2건 넘게 밀린 주문을 먼저 잡는다. 그다음 기다린 주문, 그다음 긴급 순이다.
  - 일반 새 주문 중 운반 205m를 넘는 것에는 87.5m 넘게 떨어진 빈 차를 보낸다.
- 차이: 같은 24대지만 루트(w vs qo), 먼 차 기준(20m vs 87.5m), 통로(D1 vs D3)가 다르다.
- 공개 4위 fc8d(D1)는 세 번째 루트 `qo min 1`을 쓴다. 대기 1건 이하 출발지 → 기다린 주문 → 새 긴급 순이다.

<sub>통로: D1 `001011111110000001101000111101110101` · D2 `000011111110001110011111100100110101`</sub>

## Case 3

리더보드 1위 기록: **962.28** (박진홍, 진홍 주말 공유 문서 11/28 10:59 제출 (jsm 962.45 답에서 출발))

### 대시보드 상위 (공개 11–15)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **962.2805** | 1–500 977.1331 | 22 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11291405 |
| 2 | **962.2805** | 1–500 977.1420 | 22 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11291312 |
| 3 | **962.4482** | 1–500 979.5062 | 22 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11271939 |

<details open><summary>1위 578776f3f016 트리 (22대, D1) · <a href="trees/case3-578776f3f016.csv">CSV</a></summary>

![Case 3 578776f3f016](trees/case3-578776f3f016.png)

<sub>1. w max 0.0313 → ≤:2 / >:3<br>2. urg min 0.5 → ≤:4 / >:5<br>3. de min 160 → ≤:6 / >:7<br>4. dl min 270 → ≤:끝 / >:8<br>5. dl min 230 → ≤:끝 / >:9<br>6. urg max 0.5<br>7. urg min 0.5<br>8. de max 150<br>9. de max 20</sub>

</details>

<details><summary>2위 4a84a76625ef 트리 (22대, D1) · <a href="trees/case3-4a84a76625ef.csv">CSV</a></summary>

![Case 3 4a84a76625ef](trees/case3-4a84a76625ef.png)

<sub>1. w max 0.0314 → ≤:2 / >:3<br>2. urg min 0.5 → ≤:4 / >:5<br>3. de min 160 → ≤:6 / >:7<br>4. dl min 270 → ≤:끝 / >:8<br>5. dl min 230 → ≤:끝 / >:9<br>6. urg max 0.5<br>7. urg min 0.5<br>8. de max 140<br>9. de max 20</sub>

</details>

<details><summary>3위 27d7ec47e34c 트리 (22대, D1) · <a href="trees/case3-27d7ec47e34c.csv">CSV</a></summary>

![Case 3 27d7ec47e34c](trees/case3-27d7ec47e34c.png)

<sub>1. w max 0.03 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 100 → ≤:6 / >:7<br>4. dl min 260 → ≤:끝 / >:8<br>5. dl min 220 → ≤:끝 / >:9<br>6. urg max 0.5<br>7. dl max 200<br>8. de max 140<br>9. de max 40</sub>

</details>

### 범용성 상위 (시드 1–500)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **974.5400** | 11–15 974.4337 | 22 | D1 | 9 | 곽민재 | kmj: experiments/case3/KMJ-1127-V3-C3/answer.csv |
| 2 | **974.6897** | 11–15 976.4427 | 22 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11272053 |
| 3 | **974.7864** | 11–15 976.4710 | 22 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11271811 |

<details open><summary>1위 0f61d990ab1e 트리 (22대, D1) · <a href="trees/case3-0f61d990ab1e.csv">CSV</a></summary>

![Case 3 0f61d990ab1e](trees/case3-0f61d990ab1e.png)

<sub>1. w max 0.0005 → ≤:2 / >:3<br>2. urg min 0.5 → ≤:4 / >:5<br>3. de min 179.7 → ≤:6 / >:7<br>4. dl min 270 → ≤:끝 / >:8<br>5. dl min 230 → ≤:끝 / >:9<br>6. urg max 0.5<br>7. urg min 0.5<br>8. de max 150<br>9. de max 70</sub>

</details>

<details><summary>2위 af817b334101 트리 (22대, D1) · <a href="trees/case3-af817b334101.csv">CSV</a></summary>

![Case 3 af817b334101](trees/case3-af817b334101.png)

<sub>1. w max 0 → ≤:2 / >:3<br>2. urg min 0.5 → ≤:4 / >:5<br>3. de min 140 → ≤:6 / >:7<br>4. dl min 270 → ≤:끝 / >:8<br>5. dl min 230 → ≤:끝 / >:9<br>6. urg max 0.5<br>7. urg min 0.5<br>8. de max 150<br>9. de max 80</sub>

</details>

<details><summary>3위 cabcd6bc1e65 트리 (22대, D1) · <a href="trees/case3-cabcd6bc1e65.csv">CSV</a></summary>

![Case 3 cabcd6bc1e65](trees/case3-cabcd6bc1e65.png)

<sub>1. w max 0 → ≤:2 / >:3<br>2. urg min 0.5 → ≤:4 / >:5<br>3. de min 140 → ≤:6 / >:7<br>4. dl min 270 → ≤:끝 / >:8<br>5. dl min 230 → ≤:끝 / >:9<br>6. urg max 0.5<br>7. urg min 0.5<br>8. de max 150<br>9. de max 60</sub>

</details>

### 상위권 전략

- 대시보드 4a84(22/D1): 루트 `w max 0.0314`로 0.03분 넘게 기다린 주문을 먼저 잡는다.
  - 새 주문: 일반은 운반 270m 초과면 140m 넘게 떨어진 빈 차, 긴급은 운반 230m 초과면 20m 넘게 떨어진 빈 차를 보낸다. 새 주문 중 비긴급이 먼저다.
  - 기다린 주문: 공차 160m 이내를 먼저 잡고 그 안에서 긴급 우선이다. 160m 밖이면 비긴급 우선이다.
- 동점 5787(0f61 출발)은 일반 새 주문의 먼 차 기준만 150m(0f61과 같음)로 다르고 공개 점수가 같다.
- 강건성 0f61(곽민재, 22/D1): 같은 뼈대다. 다만 루트 0.0005로 진짜 새 주문만 새 주문으로 본다. 반경 179.7m, 긴급 먼 차 기준 70m다.
- 두 목표의 차이는 루트 경계(0.03 vs 0.0005)와 기다린 주문 반경(160m vs 179.7m), 긴급 먼 차 기준(20m vs 70m)이다.

<sub>통로: D1 `1111111100000000011111011001101`</sub>

## Case 4

리더보드 1위 기록: **788.95** (박진홍, 진홍 발표 문서 11/26 14:02 (답안 미푸시))

### 대시보드 상위 (공개 11–15)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **789.2041** | 1–500 793.3858 | 18 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11272053 |
| 2 | **789.2102** | 1–500 793.3717 | 18 | D2 | 9 | 장승민 | jsm 자동 탐색 auto-11272053 |
| 3 | **789.2102** | 1–500 793.3902 | 18 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11281211 |

<details open><summary>1위 1e358630afb0 트리 (18대, D1) · <a href="trees/case4-1e358630afb0.csv">CSV</a></summary>

![Case 4 1e358630afb0](trees/case4-1e358630afb0.png)

<sub>1. w min 0.001 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 90 → ≤:6 / >:7<br>4. dl min 149.7 → ≤:끝 / >:8<br>5. qo max 2<br>6. urg max 0.5 → ≤:9 / >:끝<br>7. urg min 0.5<br>8. de max 95.9<br>9. dl max 60</sub>

</details>

<details><summary>2위 60faf3b07318 트리 (18대, D2) · <a href="trees/case4-60faf3b07318.csv">CSV</a></summary>

![Case 4 60faf3b07318](trees/case4-60faf3b07318.png)

<sub>1. w max 0.003 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 90 → ≤:6 / >:7<br>4. dl max 149.7 → ≤:끝 / >:8<br>5. qo max 2<br>6. dl max 60 → ≤:끝 / >:9<br>7. urg min 0.5<br>8. de max 95.9<br>9. urg max 0.5</sub>

</details>

<details><summary>3위 bdcffba1caf7 트리 (18대, D1) · <a href="trees/case4-bdcffba1caf7.csv">CSV</a></summary>

![Case 4 bdcffba1caf7](trees/case4-bdcffba1caf7.png)

<sub>1. w min 0 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 90 → ≤:6 / >:7<br>4. dl min 149.7 → ≤:끝 / >:8<br>5. qo max 2<br>6. urg max 0.5 → ≤:9 / >:끝<br>7. urg min 0.5<br>8. de max 95.9<br>9. dl max 60</sub>

</details>

### 범용성 상위 (시드 1–500)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **790.4171** | 11–15 793.9583 | 18 | D3 | 9 | 장승민 | jsm 자동 탐색 auto-11272134 |
| 2 | **790.4409** | 11–15 794.7275 | 18 | D4 | 9 | 장승민 | jsm 자동 탐색 auto-11291214 |
| 3 | **790.4416** | 11–15 794.7275 | 18 | D4 | 9 | 장승민 | jsm 자동 탐색 auto-11271901 |

<details open><summary>1위 76de42acbc69 트리 (18대, D3) · <a href="trees/case4-76de42acbc69.csv">CSV</a></summary>

![Case 4 76de42acbc69](trees/case4-76de42acbc69.png)

<sub>1. w min 0.001 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 90 → ≤:6 / >:7<br>4. dl min 149.7 → ≤:끝 / >:8<br>5. qo max 2<br>6. urg max 0.5 → ≤:9 / >:끝<br>7. dl min 105<br>8. de max 95.9<br>9. dl max 141.2</sub>

</details>

<details><summary>2위 e922c918dd1f 트리 (18대, D4) · <a href="trees/case4-e922c918dd1f.csv">CSV</a></summary>

![Case 4 e922c918dd1f](trees/case4-e922c918dd1f.png)

<sub>1. w min 0.0033 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 81.2 → ≤:6 / >:7<br>4. dl min 149.7 → ≤:끝 / >:8<br>5. qo min 2<br>6. urg max 0.5<br>7. qo min 6 → ≤:끝 / >:9<br>8. de max 95.9<br>9. urg max 0.5</sub>

</details>

<details><summary>3위 00b1d7fe900d 트리 (18대, D4) · <a href="trees/case4-00b1d7fe900d.csv">CSV</a></summary>

![Case 4 00b1d7fe900d](trees/case4-00b1d7fe900d.png)

<sub>1. w min 0.003 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:5<br>3. de min 81.2 → ≤:6 / >:7<br>4. dl min 149.7 → ≤:끝 / >:8<br>5. qo min 2<br>6. urg max 0.5<br>7. qo min 6 → ≤:끝 / >:9<br>8. de max 95.9<br>9. urg max 0.5</sub>

</details>

### 상위권 전략

- 대시보드 1e358(18/D13): 루트 `w min 0.001`로 새 주문과 기다린 주문을 가른다.
  - 새 주문: 일반 주문 중 운반 149.7m 넘는 것에는 95.9m 넘게 떨어진 빈 차를 먼저 보낸다. 긴급 주문은 가까운 차다.
  - 기다린 주문: 공차 90m 이내 → 긴급 → 운반 60m 초과 순이다. 90m 밖이면 비긴급 우선이다.
- 강건성 76de(18/D9): 9노드 중 7노드가 같고 잎 두 개만 다르다.
  - 90m 밖 기다린 주문 중 운반 105m 이하를 우선한다. 가까운 비긴급 주문 중 운반 141.2m 초과를 우선한다.
  - 통로는 44번째 자리 하나만 다르다. 76de를 public으로 오르게 하면 이 자리를 D13으로 뒤집고 1e358로 돌아간다.
- 1-500 2~4위 D6 계열(0078·e922·00b1)은 반경 81.2m와 출발지 대기 기준의 기다린 주문 가지를 쓴다.

<sub>통로: D1 `1111111111011111111000001111100111100000110110001101000100011110011111101111` · D2 `1111111111011111111000001111100111100000110110011101000100011110011111101111` · D3 `1111111111011111111000001111100111100000110010001101000100011110011111101111` · D4 `1111111111011111111000001111100111100000110010011101000100011110011111101111`</sub>

## Case 5

리더보드 1위 기록: **770.82** (박진홍, 진홍 발표 문서 11/26 14:02 (답안 미푸시))

### 대시보드 상위 (공개 11–15)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **770.8816** | 1–500 786.7907 | 23 | D1 | 9 | 박진홍 | jinhong-experiments: jinhong/case5/cand_77088.csv |
| 2 | **770.8819** | 1–500 786.8071 | 23 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11272134 |
| 3 | **770.8819** | 1–500 786.8488 | 23 | D1 | 9 | 장승민 | jsm 자동 탐색 auto-11271939 |

<details open><summary>1위 aed2f894f8a5 트리 (23대, D1) · <a href="trees/case5-aed2f894f8a5.csv">CSV</a></summary>

![Case 5 aed2f894f8a5](trees/case5-aed2f894f8a5.png)

<sub>1. w min 0.02 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:끝<br>3. de min 150 → ≤:5 / >:6<br>4. dl min 135 → ≤:끝 / >:7<br>5. dl max 75<br>6. qo min 1 → ≤:8 / >:9<br>7. de max 150<br>8. dl min 160<br>9. urg min 0.5</sub>

</details>

<details><summary>2위 c31d57706fcb 트리 (23대, D1) · <a href="trees/case5-c31d57706fcb.csv">CSV</a></summary>

![Case 5 c31d57706fcb](trees/case5-c31d57706fcb.png)

<sub>1. w min 0.02 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:끝<br>3. de min 140 → ≤:5 / >:6<br>4. dl min 135 → ≤:끝 / >:7<br>5. dl max 45<br>6. qo min 1 → ≤:8 / >:9<br>7. de max 150<br>8. dl min 225<br>9. urg min 0.5</sub>

</details>

<details><summary>3위 ef5d674637bf 트리 (23대, D1) · <a href="trees/case5-ef5d674637bf.csv">CSV</a></summary>

![Case 5 ef5d674637bf](trees/case5-ef5d674637bf.png)

<sub>1. w min 0.03 → ≤:2 / >:3<br>2. urg max 0.5 → ≤:4 / >:끝<br>3. de min 155 → ≤:5 / >:6<br>4. dl min 135 → ≤:끝 / >:7<br>5. dl max 45 → ≤:8 / >:끝<br>6. dl max 125 → ≤:끝 / >:9<br>7. de max 150<br>8. qo min 2<br>9. urg min 0.5</sub>

</details>

### 범용성 상위 (시드 1–500)

| 순위 | 점수 | 다른 목표 점수 | 대수 | 통로 | 노드 | 만든 사람 | 출처 |
|---|---|---|---|---|---|---|---|
| 1 | **774.7800** | 11–15 777.9406 | 22 | D2 | 9 | 장승민 | jsm 자동 탐색 auto-11271811 |
| 2 | **774.7987** | 11–15 777.9406 | 22 | D2 | 9 | 장승민 | jsm 자동 탐색 auto-11280859 |
| 3 | **774.8178** | 11–15 778.1986 | 22 | D2 | 9 | 장승민 | jsm 자동 탐색 auto-11280651 |

<details open><summary>1위 b9a1e3692503 트리 (22대, D2) · <a href="trees/case5-b9a1e3692503.csv">CSV</a></summary>

![Case 5 b9a1e3692503](trees/case5-b9a1e3692503.png)

<sub>1. w max 0.001 → ≤:2 / >:3<br>2. dl max 155 → ≤:끝 / >:4<br>3. de min 90 → ≤:5 / >:6<br>4. de max 150<br>5. urg max 0.5 → ≤:7 / >:끝<br>6. urg min 0.5 → ≤:끝 / >:8<br>7. qo max 1 → ≤:9 / >:끝<br>8. dl max 85<br>9. dl min 85</sub>

</details>

<details><summary>2위 361c5a1a4a41 트리 (22대, D2) · <a href="trees/case5-361c5a1a4a41.csv">CSV</a></summary>

![Case 5 361c5a1a4a41](trees/case5-361c5a1a4a41.png)

<sub>1. w max 0.001 → ≤:2 / >:3<br>2. dl max 155 → ≤:끝 / >:4<br>3. de min 90 → ≤:5 / >:6<br>4. de max 150<br>5. urg max 0.5 → ≤:7 / >:끝<br>6. urg min 0.5 → ≤:끝 / >:8<br>7. qo max 1 → ≤:9 / >:끝<br>8. qo max 3<br>9. dl min 85</sub>

</details>

<details><summary>3위 1cf4fa442041 트리 (22대, D2) · <a href="trees/case5-1cf4fa442041.csv">CSV</a></summary>

![Case 5 1cf4fa442041](trees/case5-1cf4fa442041.png)

<sub>1. w max 0.001 → ≤:2 / >:3<br>2. dl max 155 → ≤:끝 / >:4<br>3. de min 90 → ≤:5 / >:6<br>4. de max 150<br>5. urg max 0.5 → ≤:7 / >:끝<br>6. urg min 0.5 → ≤:끝 / >:8<br>7. qo max 1 → ≤:9 / >:끝<br>8. dl max 205<br>9. dl min 125</sub>

</details>

### 상위권 전략

- 대시보드 aed2(23/D1): 루트 `w min 0.02`로 빈 차가 생기면 0.02분 안에 들어온 주문을 먼저 잡는다.
  - 새 주문: 일반 주문 중 운반 135m 넘는 것에는 150m 넘게 떨어진 빈 차를 보낸다. 긴급은 가까운 차다.
  - 기다린 주문: 공차 150m 이내 → 운반 75m 초과 순이다.
- 강건성 b9a1(22/D2): 루트 `w max 0.001`로 기다린 주문을 먼저 잡는다.
  - 새 주문: 긴급 여부와 관계없이 운반 155m 넘으면 150m 넘게 떨어진 빈 차를 보낸다.
  - 기다린 주문: 공차 90m 이내 → 긴급 → 출발지 대기 1건 초과 → 운반 85m 이하 순이다.
- 차이: 대수(23 vs 22), 통로(D1 vs D2), 기다린 주문 반경(150m vs 90m).

<sub>통로: D1 `111000010000011110100001101100` · D2 `111000010011100001000001100011`</sub>

