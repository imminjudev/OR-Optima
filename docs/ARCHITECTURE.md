# OR-Optima System Architecture

## 1. 시스템 설계 목표

OR-Optima는 최적화 알고리즘, 연구 실험,
데이터 관리 및 시각화 기능을 분리한 시스템이다.

설계 목표는 다음과 같다.

- 최적화 엔진과 웹 애플리케이션의 분리
- 알고리즘 구현 간 공통 데이터 형식 사용
- 독립적인 제약조건 검증
- 동적 일정 변경 및 이력 관리
- 동일한 실험 조건에 대한 재현성 확보

## 2. 시스템 구성

| Layer | Responsibility |
|---|---|
| Presentation | 사용자 인터페이스 및 결과 시각화 |
| Controller | REST API 요청 및 응답 |
| Service | 작업 실행, 최적화 엔진 호출 및 결과 처리 |
| Repository | 데이터베이스 접근 |
| Optimization | 일정 생성 및 최적화 |
| Simulation | 수술시간 불확실성 및 실제 실행 평가 |
| Research | 반복 실험, 통계 분석 및 추천 |

Spring Boot 백엔드는 C++ 실행 파일 및 Python 정확해법을
별도의 프로세스로 실행한다.

모듈 사이의 문제 입력과 일정 출력은 JSON을 사용한다.

## 3. Optimization Engine

### 3.1 Problem Model

수술 일정 최적화 문제는 다음 객체로 구성된다.

| Entity | Description |
|---|---|
| Surgery | 수술 종류, 예상 시간, 도착시간, 우선순위 |
| Operating Room | 수술실 가용시간 및 적합성 |
| Surgeon | 전문과, 가용시간, 근무 제한 |
| Nurse | 가용시간 및 근무 제한 |
| Equipment | 장비 유형과 가용시간 |
| Schedule | 수술별 시간 및 자원 배정 결과 |

시간은 분 단위로 표현한다.

### 3.2 Scheduling Core

| Component | Responsibility |
|---|---|
| ResourceCalendar | 자원 예약 및 시간 충돌 검색 |
| ConstraintValidator | 일정의 제약조건 검증 |
| ScheduleDecoder | 탐색 표현을 실행 가능한 일정으로 변환 |
| ObjectiveEvaluator | 일정 평가 지표 및 목적함수 계산 |
| ExactSolutionValidator | CP-SAT 결과의 C++ 측 검증 |

### 3.3 Schedule Representation

최적화 후보는 수술 순서와 수술실 배정 정보를 사용한다.

ScheduleDecoder는 해당 정보를 기반으로
수술 가능한 시간 및 의료 자원을 탐색한다.

이를 통해 메타휴리스틱 탐색 문제와 실제 자원 배정 문제를
분리한다.

모든 후보가 전체 수술의 배정에 성공하는 것은 아니며,
배정하지 못한 수술에는 목적함수 페널티를 적용한다.

## 4. Constraint Model

시스템에서 고려하는 주요 제약조건은 다음과 같다.

1. 같은 수술의 중복 배정 금지
2. 수술실 중복 사용 금지
3. 의료진 중복 배정 금지
4. 의료 장비 중복 사용 금지
5. 의사 전문과 적합성
6. 수술실 및 의료 장비 적합성
7. 수술 사이 청소 및 준비시간
8. 의료 자원 가용시간
9. 연속 근무시간 및 휴식시간 제한
10. 환자 도착시간 이전 수술 시작 금지

제약조건을 위반한 일정과 미배정 수술을 포함하는 유효한
부분 일정은 서로 구분한다.

## 5. Objective Function

정적 스케줄링은 가중합 목적함수를 최소화한다.

$$
J = w_i I + w_o O + w_e W_e + w_r W_r + P U
$$

| Symbol | Description |
|---|---|
| I | 수술 사이 청소시간을 제외한 유휴시간 |
| O | 수술실, 의사, 간호사의 초과근무 합계 |
| W_e | 예약 수술 대기시간 |
| W_r | 응급 수술 대기시간 |
| U | 미배정 수술 건수 |
| P | 미배정 수술 한 건당 페널티 |

미배정 수술 페널티는 문제의 가중 비용 상한을 기반으로
설정한다.

이를 통해 수술을 배정하지 않는 방식으로
운영 비용만 인위적으로 줄이는 현상을 방지한다.

수술실 가동률은 정규 운영시간 중 실제 수술시간의 비율로
별도 계산한다.

수술실 유휴시간 지표는 연속된 수술 사이의 유휴시간을
의미하며, 수술실의 하루 전체 미사용시간과 동일하지 않다.

## 6. Optimization Algorithms

### 6.1 Baseline Algorithms

FIFO, SPT, Priority는 정해진 규칙을 사용하여
수술 처리 순서를 구성한다.

Greedy Local Search는 이웃 후보를 평가하면서
목적함수 개선을 탐색한다.

### 6.2 Simulated Annealing

Simulated Annealing은 다음 요소로 구성된다.

- 초기 일정 생성
- Swap, Insert, Reverse 기반 이웃 탐색
- 목적함수 변화량 평가
- Metropolis Acceptance Criterion
- Geometric Cooling
- Best Solution Tracking

비용 증가량을 delta라고 할 때,
악화된 후보의 수용 확률은 다음과 같다.

$$
p = \exp(-\Delta / T)
$$

확률적인 수용 정책을 통해 지역 최적해에서
벗어날 가능성을 확보한다.

### 6.3 Genetic Algorithm

Genetic Algorithm은 수술 순열 및 수술실 배정 정보를
염색체로 표현한다.

주요 연산:

- Population Initialization
- Tournament Selection
- Order Crossover
- Room Gene Crossover
- Mutation
- Elitism

GA-LS는 Genetic Algorithm에 Local Search를 결합한
하이브리드 알고리즘이다.

### 6.4 CP-SAT

Python과 Google OR-Tools를 사용한다.

주요 모델링 요소:

- Optional Interval Variables
- Medical Resource Assignment
- Non-overlapping Schedules
- Continuous Work Constraints
- Weighted Objective Function

CP-SAT 결과는 C++ 검증기를 통해 평가한다.

시간 제한 내 FEASIBLE 해를 찾는 것과
OPTIMAL 상태를 증명하는 것을 구분한다.

## 7. Dynamic Rescheduling

실제 운영환경에서는 응급 수술이 도착하거나
예상 수술시간이 변경될 수 있다.

OR-Optima는 다음 이벤트를 지원한다.

- Emergency Arrival
- Surgery Delay

### 7.1 Frozen Schedule

이벤트 발생 시점 이전에 시작된 수술은 보호한다.

- 완료 수술의 일정 변경 금지
- 진행 중 수술의 시작시간 및 자원 변경 금지
- 진행 중 수술의 예상 종료시간 조정 허용
- 미래 수술에 대한 부분 재탐색

### 7.2 Stability Evaluation

StabilityEvaluator는 기존 일정과 새로운 일정을 비교한다.

| Metric | Description |
|---|---|
| Changed Surgeries | 시간 또는 자원이 변경된 미래 수술 |
| Start Shift | 기존 시작시간과의 차이 |
| Room Changes | 수술실 변경 건수 |
| Surgeon Changes | 담당 의사 변경 건수 |
| Nurse Changes | 간호사 구성 변경 건수 |
| Equipment Changes | 장비 구성 변경 건수 |
| Dropped Surgeries | 기존 배정 이후 미배정된 수술 |

동적 재스케줄링 목적함수는 다음과 같다.

$$
J_{dynamic} = J_{operational} + \lambda D
$$

D는 변경 유형별 가중합 안정성 비용이다.

lambda가 증가하면 일정 변경에 대한 페널티가 증가한다.

이를 통해 운영 효율성과 일정 안정성 사이의
관계를 실험할 수 있다.

## 8. Stochastic Simulation

### 8.1 DurationSampler

예상 수술시간을 평균으로 하는 로그정규분포를 사용한다.

평균 m과 변동계수 CV에 대해 다음과 같이 계산한다.

$$
\sigma^2 = \ln(1 + CV^2)
$$

$$
\mu = \ln(m) - \frac{\sigma^2}{2}
$$

생성된 수술시간은 분 단위 양의 정수로 변환한다.

### 8.2 ScheduleExecutionSimulator

계획된 일정과 실제 수술시간 시나리오를 입력받는다.

실제 실행에서 기존의 자원 배정 및 순서를 기반으로
충돌이 발생하지 않도록 시작시간을 조정한다.

가용시간 또는 근무 제약을 만족할 수 없는 수술은
취소로 기록한다.

이는 매 시나리오마다 전역 최적화를 다시 수행하는 방식과
구분되는 실행 정책 평가 모델이다.

### 8.3 MonteCarloSimulator

동일한 계획 일정에 여러 수술시간 시나리오를 적용한다.

주요 결과:

- 평균 운영 비용
- 표준편차
- 분위수
- 상위 꼬리 평균
- 평균 초과근무
- 취소 확률
- 미배정 응급 수술 발생 확률

## 9. Robust Optimization

Robust Simulated Annealing은 확정적 목적함수에
확률적 운영 위험을 반영한다.

$$
R = (1-\beta) E[J] + \beta CVaR_{1-q}(J)
$$

$$
J_{robust} = (1-\alpha)J_{nominal} + \alpha R
$$

| Symbol | Description |
|---|---|
| alpha | 확률적 위험 반영 가중치 |
| beta | 상위 꼬리 위험 반영 가중치 |
| q | 비용 상위 꼬리 비율 |
| E[J] | 시나리오 평균 비용 |
| CVaR | 상위 꼬리 비용 평균 |

모든 탐색 후보는 동일한 학습 시나리오 집합을 사용한다.

이를 통해 후보마다 서로 다른 랜덤 시나리오가 적용되는
경우보다 비교의 일관성을 높인다.

최종 성능 평가에는 별도의 평가 시드 및 시나리오를 사용한다.

## 10. Backend Architecture

Spring Boot MVC 및 계층형 아키텍처를 사용한다.

### Controller

REST 요청 수신, 입력 검증 및 응답을 담당한다.

### Service

- 최적화 작업 실행
- 외부 프로세스 관리
- 실행 제한시간 관리
- 결과 JSON 처리
- 재스케줄링 및 시뮬레이션 작업 처리

### Repository

Spring Data JPA를 사용하여
실험 데이터 및 결과를 조회하고 저장한다.

## 11. Database

MySQL은 다음과 같은 연구 데이터를 관리한다.

- 문제 데이터셋
- 스케줄링 실험
- 실험 실행 상태 및 결과
- 강건성 시뮬레이션 결과
- 동적 재스케줄링 변경 이력

동일한 실험의 후속 재스케줄링 결과를
순차적인 변경 이력으로 조회할 수 있다.

테스트 환경에는 별도의 데이터베이스를 사용한다.

## 12. Frontend

웹 페이지는 Spring Boot의 정적 리소스로 제공된다.

- Dashboard
- Scheduling
- Results
- Experiments
- Robustness
- Dynamic Rescheduling

JavaScript는 REST API를 호출하여
일정표, 평가 지표 및 실험 결과를 표시한다.

## 13. Testing Strategy

| Layer | Test Type |
|---|---|
| C++ Model | Unit Test |
| Scheduling Core | Constraint and Decoder Test |
| Optimization | Algorithm Test |
| Dynamic / Simulation | Scenario Test |
| C++ CLI | Integration Test |
| Spring Boot | JUnit / MockMvc |
| MySQL | Repository Integration Test |
| Research | Python Unit Test |
| Experiment Pipeline | Pilot Integration Test |

## 14. Engineering Limitations

- 단일 연구용 배포 환경을 전제로 한다.
- 실제 병원 정보시스템과 연동하지 않는다.
- 실시간 임상 의사결정에 필요한 인증 및 검증을 제공하지 않는다.
- 수술시간 불확실성과 자원 제약은 모델링된 가정에 의존한다.
- 알고리즘 병렬 가속은 본 문서의 검증된 성능 지표에 포함하지 않는다.