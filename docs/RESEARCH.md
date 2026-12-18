# OR-Optima Research Methodology

## 1. Research Questions

### RQ1. Algorithm Performance

정적 수술실 스케줄링 문제에서
규칙 기반 알고리즘과 메타휴리스틱의 성능 차이는 어떠한가?

### RQ2. Optimality

작은 규모의 문제에서 메타휴리스틱 알고리즘의 해는
CP-SAT 최적해 또는 하한에 얼마나 근접하는가?

### RQ3. Robustness

수술시간 불확실성을 목적함수에 반영하는 방식이
평균 운영 비용과 상위 꼬리 위험을 감소시키는가?

### RQ4. Dynamic Stability

안정성 페널티가 응급 수술 및 지연 상황에서
기존 일정의 변경량과 운영 효율성에 어떠한 영향을 주는가?

### RQ5. Scalability

수술 건수 및 후보 평가 예산이 증가할 때
알고리즘별 실행시간과 해 품질은 어떻게 변하는가?

### RQ6. Algorithm Recommendation

문제 규모, 응급 비율 및 실행시간 조건에 따라
어떤 알고리즘과 계산 예산 조합이 적합한가?

## 2. Dataset Design

실제 환자 정보를 사용하지 않고
합성 수술실 스케줄링 데이터를 생성한다.

| Scale | Surgeries | Rooms | Surgeons | Nurses |
|---|---:|---:|---:|---:|
| Tiny | 5 | 2 | 3 | 6 |
| Small | 10 | 3 | 6 | 9 |
| Medium | 30 | 8 | 18 | 24 |
| Large | 60 | 16 | 33 | 48 |

### Full Profile

- Dataset Seeds: 1001-1010
- Solver Seeds: 2001-2003
- Emergency Targets: 0%, 10%, 30%
- Candidate Evaluation Budget: 200
- CP-SAT Time Limit: 60 seconds
- Dataset Count: 120

응급 비율은 데이터 생성 시 목표 비율이며,
정수 수술 건수에 따라 실제 비율과 차이가 있을 수 있다.

### Pilot Profile

- Scales: Small, Medium
- Dataset Seeds: 1001, 1002
- Solver Seeds: 2001, 2002
- Emergency Targets: 0%, 30%
- Candidate Evaluation Budget: 20
- CP-SAT Time Limit: 10 seconds
- Dataset Count: 8

실제 실험 조건은 research/phase16/design.json 및
생성된 design_snapshot.json을 기준으로 한다.

## 3. Experiment A: Algorithm Benchmark

비교 알고리즘:

- FIFO
- SPT
- Priority
- Greedy
- SA
- GA
- GA-LS
- CP-SAT

확률적 탐색 알고리즘은 여러 Solver Seed로 반복 실행한다.

CP-SAT은 수술 건수가 10건 이하인 문제와
지정된 데이터셋 시드에 적용한다.

Full 실험의 예정 실행 횟수는 1578회이다.

### Evaluation Metrics

- Objective Value
- Completion Rate
- Unassigned Surgeries
- Unassigned Emergency Surgeries
- Operating Room Utilization
- Overtime
- Patient Waiting Time
- Optimization Time

## 4. Experiment B: Optimality Evaluation

CP-SAT이 최적해를 증명한 경우 다음 지표를 사용한다.

$$
Gap_{optimal} =
\frac{J_h-J^*}{J^*}\times100
$$

J_h는 메타휴리스틱 해의 목적함수이며,
J*는 증명된 최적해의 목적함수이다.

최적성이 증명되지 않은 경우에는
유효한 CP-SAT Best Bound를 이용한
Lower-bound Gap을 별도로 보고한다.

최적해를 찾지 못했다는 이유만으로
메타휴리스틱 해가 잘못되었다고 판단하지 않는다.

분모가 0이고 비교 대상이 양수인 경우
비율 지표를 정의하지 않는다.

정확해법과 C++ 검증 모델 사이의 불일치는
별도로 기록하고 분석 전에 확인한다.

## 5. Experiment C: Robust Optimization

비교 알고리즘:

- Standard SA
- Robust SA

### Independent Variables

| Parameter | Values |
|---|---|
| Coefficient of Variation | 0.0, 0.1, 0.2, 0.35 |
| Training Scenarios | 32 |
| Training Seeds | 3001, 3002, 3003 |
| Evaluation Trials | 256 |
| Evaluation Seed | 4001 |
| Robustness Weight | 0.5 |
| Tail Weight | 0.25 |
| Tail Fraction | 0.1 |

Full 실험:

- 실험 그룹: 1440
- 알고리즘 실행: 5760
- 대응 비교: 4320
- 평가용 몬테카를로 시행: 1474560

Standard SA와 Robust SA는 동일 조건 및 평가 시나리오에서
비교한다.

### Research Metrics

- Mean Objective
- P95 Objective
- CVaR
- Cancellation Probability
- Emergency Failure Probability
- Expected Overtime
- Optimization Runtime

강건성 최적화의 계산 비용은 일반 SA와 다르므로
동일 후보 평가 예산이 동일 계산시간을
의미하지 않는다는 점에 유의한다.

## 6. Experiment D: Dynamic Rescheduling

### Event Scenarios

- Emergency Arrival
- Surgery Delay: 10 minutes
- Surgery Delay: 30 minutes
- Surgery Delay: 60 minutes

### Stability Weights

- 0
- 1
- 10
- 100

동일한 초기 일정과 이벤트 조건에서
안정성 가중치의 영향을 비교한다.

Full 실험:

- 초기 일정 그룹: 360
- 재스케줄링 예정 실행: 5760

### Research Metrics

- Operational Objective
- Combined Objective
- Stability Cost
- Changed Surgeries
- Start Shift Minutes
- Dropped Surgeries
- Emergency Waiting Time
- Rescheduling Runtime

유효한 지연 대상이 없는 경우 등
실험 조건을 구성할 수 없는 사례는
SKIPPED로 기록할 수 있다.

SKIPPED는 정상 수행 및 검증된 결과와 구분한다.

안정성 가중치가 다른 실험에서는 결합 목적함수 자체만으로
단순 순위를 결정하지 않고 운영 비용과 안정성 비용을
함께 비교한다.

## 7. Experiment E: Scalability and Convergence

SA, GA, GA-LS에 대해 문제 규모와
후보 평가 예산을 변화시킨다.

### Candidate Evaluation Budgets

Pilot:

- 20
- 50
- 100

Full:

- 20
- 50
- 100
- 200

Priority Scheduler를 참조 알고리즘으로 포함한다.

Full 예정 실행 횟수는 4440회이다.

측정 지표:

- Solution Quality
- Optimization Runtime
- Candidate Evaluation Count
- Convergence Characteristics
- Robust Optimization Overhead

후보 평가 횟수가 동일하더라도
후보당 연산 비용은 알고리즘에 따라 달라질 수 있다.

따라서 해 품질과 실행시간을 함께 보고한다.

## 8. Algorithm Recommendation

실험 결과를 기반으로 문제 규모 및 응급 비율별
알고리즘과 계산 예산 조합을 평가한다.

### Runtime Conditions

- 10 ms
- 50 ms
- 100 ms
- 500 ms
- 1000 ms

실행시간과 목적함수 사이의 관계를 분석하여
경험적 추천 결과를 생성한다.

추천 결과는 측정된 실험 환경에 대한 경험적 결과이며,
실제 실행시간에 대한 보장이나 모든 문제에 대한
최적 알고리즘 선택을 의미하지 않는다.

## 9. Statistical Analysis

동일한 데이터셋과 Solver Seed 조건을
대응 비교에 활용한다.

같은 데이터셋에서 반복 실행된 결과를
독립적인 전체 표본으로 간주하지 않도록
데이터셋 시드 단위 집계를 사용한다.

### Statistical Methods

- Mean
- Median
- Standard Deviation
- Paired Comparison
- Exact Binomial Sign Test
- Holm Multiple Comparison Correction

통계적 유의성과 실제 개선량은 구분하여 해석한다.

표본 수가 작거나 차이가 없는 사례가 많은 경우
통계 검정의 검정력이 제한될 수 있다.

## 10. Reproducibility

실험 재현을 위해 다음 정보를 기록한다.

- Dataset Seed
- Solver Seed
- Training Scenario Seed
- Evaluation Scenario Seed
- Experiment Design Snapshot
- Dataset SHA-256
- Executable SHA-256
- Script SHA-256
- Experiment Configuration
- Git Commit Information
- Execution Environment
- Python Package Versions

실험 실행 중 설정 또는 바이너리가 변경되는 경우
기존 실험과 혼합하지 않도록 검증한다.

완료된 실험은 동일한 설정 및 실행 환경에서 재사용한다.

## 11. Experiment Execution

### Verify Experiment Scripts

```bash
python -m unittest discover \
    -s research/phase16 \
    -p 'test_*.py' \
    -v
```

### Preview Research Plan

```bash
python research/phase16/run_all.py \
    --profile full \
    --plan
```

### Pilot Execution

```bash
python research/phase16/run_all.py \
    --profile pilot
```

### Full Execution

```bash
python research/phase16/run_all.py \
    --profile full
```

## 12. Result Files

Full 실험의 기본 결과 저장 위치:

| Result | Directory |
|---|---|
| Datasets | data/results/phase16/full |
| Benchmark | data/results/phase16/benchmarks/full |
| Robustness | data/results/phase16/robustness/full |
| Dynamic | data/results/phase16/dynamic/full |
| Scalability | data/results/phase16/scalability/full |
| Analysis | data/results/phase16/analysis/full |
| Pipeline State | data/results/phase16/pipeline/full |

주요 통계 분석 파일:

- coverage.csv
- benchmark_summary.csv
- optimality_summary.csv
- exact_status.csv
- robustness_by_cv.csv
- dynamic_by_scenario.csv
- paired_sign_tests.csv

주요 확장성 분석 파일:

- scalability_summary.csv
- convergence_summary.csv
- recommendations.csv
- robustness_overhead_summary.csv

## 13. Planned Experiment Size

| Experiment | Planned Runs |
|---|---:|
| Algorithm Benchmark | 1578 |
| Robust Optimization | 5760 |
| Dynamic Rescheduling | 5760 |
| Scalability | 4440 |
| Total | 17538 |

별도 항목:

- Synthetic Datasets: 120
- Dynamic Initial Schedule Runs: 360
- Monte Carlo Evaluation Trials: 1474560

위 수치는 실험 설계에서 계산된 예정 규모이다.

실제로 완료한 작업 수, 실패 수 및 제외된 사례 수는
최종 연구 결과에서 별도로 보고한다.

## 14. Research Limitations

- 합성 데이터와 실제 병원 운영환경 사이에 차이가 존재한다.
- 수술시간 분포의 모수는 실제 환자 데이터로 추정하지 않았다.
- 응급 수술 발생 및 지연 시나리오는 모델링된 사건이다.
- 실제 의료적 중요도와 목적함수 가중치의 관계는 검증하지 않았다.
- CP-SAT 비교는 제한된 작은 문제에 적용된다.
- 계산 예산과 실행시간은 서로 다른 평가 기준이다.
- 실행시간은 하드웨어 및 소프트웨어 환경에 따라 달라진다.
- 경험적 추천은 연구 범위를 벗어난 문제에 일반화되지 않을 수 있다.

## 15. Research Status

실험 파이프라인 및 통계 분석 시스템 구현 완료.

Full 실험 실행, 결과 검증 및 최종 연구 결론은
실제 생성된 결과 파일을 기준으로 확정한다.