# OR-Optima Demonstration Guide

## 1. Demonstration Objective

본 시연은 수술실 스케줄링 최적화 시스템의
End-to-End 동작을 검증하고 주요 연구 기능을 소개한다.

합성 데이터를 사용하며 실제 의료적 의사결정에는
사용하지 않는다.

## 2. Initial Dataset

| Parameter | Value |
|---|---:|
| Surgeries | 10 |
| Operating Rooms | 3 |
| Surgeons | 6 |
| Nurses | 9 |
| Mobile Equipment per Type | 2 |
| Emergency Target Percent | 10 |
| Dataset Seed | 42 |

## 3. Server Preparation

```bash
bash scripts/localctl.sh doctor
```

```bash
bash scripts/localctl.sh start
```

다른 터미널에서 다음을 실행한다.

```bash
bash scripts/localctl.sh health
```

WSL IP 주소를 이용한 브라우저 접속이 필요한 경우
DEPLOYMENT.md의 WSL 접속 방법을 참고한다.

## 4. Demonstration Execution

```bash
python3 scripts/demo_local.py
```

자동 시연은 다음 작업을 수행한다.

1. 시스템 연결 상태 검증
2. 합성 데이터 생성
3. SA 기반 최초 일정 생성
4. Robust SA 기반 최초 일정 생성
5. 진행 중 수술의 20분 지연 반영
6. 신규 응급 수술 도착 반영
7. SA 몬테카를로 평가
8. Robust SA 몬테카를로 평가
9. MySQL 저장 결과 재조회 및 검증
10. 시연 결과 요약 생성

실제 백엔드 API를 호출하므로 신규 데이터셋,
최적화 실험, 동적 변경 이력 및 평가 기록이 생성된다.

## 5. Optimization Demonstration

### Standard SA

- Candidate Budget: 200
- Search Seed: 42

### Robust SA

- Candidate Budget: 200
- Search Seed: 42
- Training Scenarios: 32
- Training Seed: 3001
- Robustness Weight: 0.5
- Tail Weight: 0.25
- Tail Fraction: 0.1

두 알고리즘의 확정적 목적함수와
불확실성 환경에서의 비용을 비교한다.

## 6. Dynamic Scheduling Demonstration

### Event 1: Surgery Delay

진행 중인 수술에 20분의 지연을 추가한다.

검증 항목:

- 진행 중 수술의 시작시간 및 자원 보호
- 지연 대상 수술의 종료시간 연장
- 미래 수술 재배정
- 제약조건 검증

### Event 2: Emergency Arrival

첫 번째 재스케줄링 결과에
신규 응급 수술 이벤트를 적용한다.

검증 항목:

- 이벤트 시각의 순차성
- 이전 변경 이력 연결
- 신규 응급 수술 문제 반영
- 의료 자원 충돌 방지
- 일정 안정성 평가

## 7. Robustness Demonstration

두 최적화 결과를 동일한 평가 조건에서 비교한다.

| Parameter | Value |
|---|---:|
| Evaluation Trials | 128 |
| Evaluation Seed | 4001 |
| Coefficient of Variation | 0.2 |

평가 지표:

- Planned Objective
- Mean Objective
- P95 Objective
- Cancellation Probability

동일 시나리오를 활용하여 평가 조건을 통제한다.

단일 데이터셋의 시연 결과만으로
Robust SA의 일반적인 우월성을 주장하지 않는다.

## 8. Demonstration Output

시연 결과:

```text
data/results/demo/<run-id>/
```

주요 파일:

- health.json
- generated.json
- problem.json
- sa-job.json
- robust-sa-job.json
- delay-event.json
- delay-revision.json
- emergency-event.json
- emergency-revision.json
- sa-simulation.json
- robust-sa-simulation.json
- summary.json

summary.json에는 실험 ID, 변경 이력 ID,
평가 결과 및 웹 페이지 경로가 기록된다.

## 9. Presentation Sequence

### Dashboard

시스템 상태와 주요 실험 정보를 소개한다.

### Results

최초 SA 일정의 간트차트를 표시한다.

수술실별 배정, 의료진 배정, 목적함수와
자원 활용 지표를 설명한다.

### Dynamic Rescheduling

지연 발생 전후의 일정을 비교한다.

후속 응급 수술 이벤트의 변경 이력을 표시하고,
이미 시작된 수술이 보호된다는 점을 설명한다.

### Robustness

SA와 Robust SA의 계획 비용과
확률적 실행 비용을 비교한다.

평균 비용, P95 및 취소 위험을 설명한다.

### Research Results

실제 완료된 Full 실험의 통계 결과와
알고리즘별 추천 결과를 소개한다.

Full 실험이 아직 완료되지 않은 경우
Pilot 결과와 실험 계획을 명확히 구분한다.

## 10. Troubleshooting

- 서버에 접속할 수 없으면 health 명령으로 확인한다.
- 작업 제한시간이 초과된 경우 실험 이력을 확인한다.
- POST 요청을 무조건 반복하지 않는다.
- 기존 시연 결과를 삭제하거나 덮어쓰지 않는다.
- Full 성능 측정 중에는 시연을 병행하지 않는다.

## 11. Final Checklist

- [ ] C++ Engine Build
- [ ] C++ Unit Tests
- [ ] Python Research Tests
- [ ] Backend Integration Tests
- [ ] Database Health
- [ ] Optimization Demo
- [ ] Dynamic Rescheduling Demo
- [ ] Monte Carlo Simulation Demo
- [ ] Result Persistence Verification
- [ ] Frontend Visualization
- [ ] Full Experiment Validation
- [ ] Final Research Results