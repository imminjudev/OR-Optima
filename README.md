# OR-Optima

**Dynamic and Robust Operating Room Scheduling Optimization System**

동적 환경 및 수술시간 불확실성을 고려한 수술실 스케줄링 최적화 연구 플랫폼

## 1. 프로젝트 개요

OR-Optima는 제한된 수술실, 의료진 및 의료 장비를 대상으로
다양한 최적화 알고리즘을 적용하여 수술 일정을 생성하고,
동적 환경에서의 일정 안정성과 강건성을 분석하는 시스템이다.

일반적인 정적 스케줄링뿐만 아니라 응급 수술 발생,
예상 수술시간 초과 및 수술시간 불확실성을 고려한다.

C++ 기반 최적화 엔진, Python 기반 정확해법 및 연구 시스템,
Spring Boot 기반 REST API, MySQL 데이터베이스,
웹 기반 시각화 인터페이스로 구성된다.

> 본 프로젝트는 합성 데이터를 사용하는 연구 및 교육용
> 시뮬레이션 시스템이다. 실제 환자의 수술 일정 결정이나
> 의료적 판단을 목적으로 사용하지 않는다.

## 2. 연구 목표

- 제한된 의료 자원의 효율적인 배정
- 수술실 가동률 향상
- 환자 대기시간 및 의료진 초과근무 최소화
- 스케줄링 알고리즘별 성능 비교
- CP-SAT 기반 최적성 평가
- 응급 수술 및 수술 지연에 대한 동적 재스케줄링
- 수술시간 불확실성에 대한 강건성 최적화
- 일정 안정성과 운영 효율성 사이의 관계 분석
- 문제 규모 및 계산 예산에 따른 알고리즘 추천

## 3. 주요 기능

### Scheduling Optimization

- 수술실, 의사, 간호사 및 의료 장비 배정
- 의료 자원 충돌 방지
- 전문과 및 장비 적합성 검사
- 수술 사이 청소 및 준비시간 반영
- 의료진 연속 근무시간 및 휴식시간 제한
- 미배정 수술 페널티
- 다중 평가 지표를 반영한 가중합 목적함수

### Dynamic Rescheduling

- 응급 수술 도착 이벤트
- 수술 지연 이벤트
- 완료 및 진행 중 수술 보호
- 미래 수술 일정 재탐색
- 기존 일정과의 변경량 평가
- 순차 이벤트 처리 및 변경 이력 조회

### Robust Optimization

- 로그정규분포 기반 수술시간 샘플링
- 몬테카를로 시뮬레이션
- 실제 실행 일정의 지연 및 취소 평가
- 평균 운영 비용과 상위 꼬리 위험 평가
- Robust Simulated Annealing

### Research Platform

- 합성 데이터 생성
- 알고리즘별 벤치마크
- CP-SAT 최적성 비교
- 강건성 비교 실험
- 동적 재스케줄링 비교 실험
- 계산 예산 및 확장성 평가
- 수렴 특성 분석
- 통계 검정 및 시각화
- 실험 중단 및 재개

### Web Interface

- Dashboard
- Scheduling
- Results
- Experiments
- Robustness
- Dynamic Rescheduling
- Algorithms
- System Status

## 4. 구현 알고리즘

| Algorithm | Category | Implementation |
|---|---|---|
| FIFO | Dispatching Rule | C++ |
| SPT | Dispatching Rule | C++ |
| Priority | Dispatching Rule | C++ |
| Greedy Local Search | Heuristic | C++ |
| Simulated Annealing | Metaheuristic | C++ |
| Genetic Algorithm | Metaheuristic | C++ |
| GA + Local Search | Hybrid Metaheuristic | C++ |
| Robust Simulated Annealing | Stochastic Optimization | C++ |
| CP-SAT | Constraint Programming | Python |

추가적으로 몬테카를로 시뮬레이션과 이벤트 기반
재스케줄링 알고리즘을 구현하였다.

## 5. 기술 스택

| Component | Technology |
|---|---|
| Optimization Engine | C++20 |
| Build System | CMake |
| Engine Testing | CTest |
| JSON Processing | nlohmann/json |
| Exact Optimization | Python, Google OR-Tools |
| Research Analysis | NumPy, pandas, SciPy, Matplotlib |
| Backend | Java 21, Spring Boot MVC |
| Database | MySQL |
| ORM | Spring Data JPA, Hibernate |
| Frontend | HTML, CSS, JavaScript |
| Backend Testing | JUnit, MockMvc |
| Version Control | Git, GitHub |

## 6. 프로젝트 구조

```text
OR-Optima/
├── engine/
│   ├── include/oroptima/
│   ├── src/
│   │   ├── generator/
│   │   ├── io/
│   │   ├── scheduler/
│   │   └── simulation/
│   ├── tests/
│   └── CMakeLists.txt
├── backend/
│   ├── src/main/java/com/oroptima/backend/
│   ├── src/main/resources/
│   │   └── static/
│   │       ├── css/
│   │       └── js/
│   ├── src/test/
│   └── pom.xml
├── research/
│   ├── exact_solver/
│   └── phase16/
├── scripts/
├── data/
├── docs/
└── README.md
```

웹 인터페이스는 Spring Boot의 정적 리소스로 제공된다.

## 7. 실행 환경

권장 환경:

- Linux 또는 Windows WSL
- C++20 지원 컴파일러
- CMake 3.16 이상
- nlohmann/json 3.9 이상
- Java 21
- Maven
- MySQL
- Python 및 OR-Tools 호환 가상환경

### 7.1 저장소 다운로드

```bash
git clone https://github.com/imminjudev/OR-Optima.git

cd OR-Optima
```

### 7.2 C++ 엔진 빌드

Debian/Ubuntu 계열의 경우 필요한 패키지를 설치한다.

```bash
sudo apt update

sudo apt install \
    build-essential \
    cmake \
    nlohmann-json3-dev
```

Release 빌드:

```bash
cmake -S engine \
    -B engine/build-release \
    -DCMAKE_BUILD_TYPE=Release

cmake --build engine/build-release -j$(nproc)
```

### 7.3 C++ 엔진 테스트

```bash
ctest \
    --test-dir engine/build-release \
    --output-on-failure
```

### 7.4 Python 환경 설치

```bash
python3 -m venv ~/.venvs/oroptima

source ~/.venvs/oroptima/bin/activate

python -m pip install --upgrade pip

python -m pip install -r research/requirements.txt

python -m pip install numpy pandas scipy matplotlib
```

## 8. C++ CLI 사용 방법

### 합성 데이터 생성

```bash
mkdir -p data/synthetic

./engine/build-release/oroptima_generate \
    data/synthetic/demo_10.json \
    10 42 3 6 9 2 10
```

설정:

- 수술 10건
- 수술실 3개
- 의사 6명
- 간호사 9명
- 이동식 장비 유형당 2개
- 응급 수술 목표 비율 10%
- Seed 42

### Simulated Annealing

```bash
mkdir -p data/results

./engine/build-release/oroptima_solve \
    data/synthetic/demo_10.json \
    sa \
    data/results/demo_sa.json \
    200 \
    42
```

### Hybrid Genetic Algorithm

```bash
./engine/build-release/oroptima_solve \
    data/synthetic/demo_10.json \
    ga-ls \
    data/results/demo_ga_ls.json \
    200 \
    42
```

### Robust Simulated Annealing

```bash
./engine/build-release/oroptima_solve \
    data/synthetic/demo_10.json \
    robust-sa \
    data/results/demo_robust_sa.json \
    200 \
    42
```

CLI에서 생성된 JSON 결과에는 일정표와 평가 지표가 포함된다.

## 9. 백엔드 실행

### 9.1 MySQL 설정

새로운 설치 환경에서는 MySQL에 접속한 뒤
운영용 데이터베이스와 테스트용 데이터베이스를 생성한다.

```sql
CREATE DATABASE IF NOT EXISTS oroptima
    CHARACTER SET utf8mb4;

CREATE DATABASE IF NOT EXISTS oroptima_test
    CHARACTER SET utf8mb4;
```

애플리케이션 전용 MySQL 계정에
두 데이터베이스에 대한 권한을 부여한다.

기존 데이터베이스 및 계정이 설정되어 있다면
이를 그대로 사용할 수 있다.

### 9.2 환경 변수

```bash
export OROPTIMA_PROJECT_ROOT="$(pwd)"

export OROPTIMA_PYTHON="$(command -v python)"

export OROPTIMA_DB_URL="jdbc:mysql://127.0.0.1:3306/oroptima"

export OROPTIMA_TEST_DB_URL="jdbc:mysql://127.0.0.1:3306/oroptima_test"

export OROPTIMA_DB_USERNAME="oroptima"

read -rsp "MySQL password: " OROPTIMA_DB_PASSWORD
echo

export OROPTIMA_DB_PASSWORD
```

데이터베이스 비밀번호는 Git 저장소에 커밋하지 않는다.

### 9.3 백엔드 테스트 및 빌드

```bash
mvn -f backend/pom.xml clean verify
```

### 9.4 서버 실행

프로젝트 루트 디렉터리에서 실행한다.

```bash
java -jar backend/target/oroptima-backend-0.9.0-SNAPSHOT.jar
```

서버가 실행된 상태에서 별도의 터미널로 확인한다.

```bash
curl http://127.0.0.1:8080/api/system/health
```

웹 인터페이스:

```text
http://localhost:8080/
```

WSL 환경에서 Windows 브라우저의 localhost 연결이
동작하지 않는 경우 WSL의 IP 주소를 확인한다.

```bash
hostname -I
```

연구 및 교육용 로컬 실행을 전제로 하며,
인증 및 접근 제어 없이 외부 네트워크에 공개하지 않는다.

## 10. 주요 REST API

| Method | Endpoint | Description |
|---|---|---|
| GET | /api/system/health | 시스템 상태 조회 |
| GET | /api/system/algorithms | 알고리즘 목록 조회 |
| POST | /api/scheduling/solve | 동기식 최적화 |
| POST | /api/scheduling/jobs | 비동기 최적화 요청 |
| GET | /api/scheduling/jobs/{jobId} | 작업 상태 및 결과 |
| GET | /api/experiments | 실험 목록 조회 |
| GET | /api/datasets | 데이터셋 목록 조회 |
| POST | /api/experiments/{id}/simulations | 강건성 시뮬레이션 |
| GET | /api/simulations/{id} | 시뮬레이션 결과 |
| POST | /api/experiments/{id}/reschedules | 재스케줄링 시작 |
| POST | /api/reschedules/{id}/events | 후속 이벤트 적용 |
| GET | /api/reschedules/{id} | 재스케줄링 결과 |

## 11. 연구 실험 실행

### Pilot 실험

```bash
python research/phase16/run_all.py \
    --profile pilot
```

### Full 실험 계획

```bash
python research/phase16/run_all.py \
    --profile full \
    --plan
```

### Full 실험 실행

```bash
python research/phase16/run_all.py \
    --profile full
```

### 단계별 실행

```bash
python research/phase16/run_all.py \
    --profile full \
    --through benchmark
```

실험이 중단되면 동일한 명령어로 재개할 수 있다.

실험 결과 및 설정의 무결성을 확보하기 위하여
SHA-256 해시 검증을 사용한다.

실험 진행 중에는 엔진 실행 파일과 실험 설정을
변경하지 않는 것을 권장한다.

## 12. Full 연구 실험 설계

| Experiment | Planned Runs |
|---|---:|
| Synthetic Datasets | 120 |
| Algorithm Benchmark | 1578 |
| Robust Optimization | 5760 |
| Dynamic Rescheduling | 5760 |
| Scalability Evaluation | 4440 |
| Total Optimization-related Runs | 17538 |
| Monte Carlo Evaluation Trials | 1474560 |

위 수치는 실제 측정 결과가 아닌 사전 정의된 실험 계획이다.

별도의 동적 실험 초기 일정 생성 및 강건성 학습 시나리오
평가 비용은 별도로 고려한다.

## 13. 평가 지표

- Objective Value
- Assigned and Unassigned Surgeries
- Operating Room Utilization
- Idle Minutes
- Overtime Minutes
- Elective Waiting Minutes
- Emergency Waiting Minutes
- Makespan
- Execution Time
- Optimality Gap
- Lower-bound Gap
- Schedule Stability Cost
- Changed Surgeries
- Cancellation Probability
- CVaR
- Convergence Characteristics

## 14. 문서

- [System Architecture](docs/ARCHITECTURE.md)
- [Research Methodology](docs/RESEARCH.md)

## 15. 개발 현황

- [x] Problem Modeling
- [x] Synthetic Data Generation
- [x] Scheduling Core
- [x] Baseline Algorithms
- [x] CP-SAT Exact Optimization
- [x] Simulated Annealing
- [x] Genetic Algorithm
- [x] Hybrid Local Search
- [x] Backend Development
- [x] Frontend Development
- [x] Dynamic Rescheduling
- [x] Stochastic Simulation
- [x] Robust Optimization
- [x] Research Experiment Pipeline
- [ ] Final Full Experiment Validation
- [ ] Research Result Interpretation
- [ ] Final Deployment and Demonstration

## 16. 한계

- 실제 병원 데이터가 아닌 합성 데이터를 사용한다.
- 의료 자원 및 근무 제약은 단순화된 모델을 사용한다.
- 수술시간 확률분포는 연구를 위한 가정이다.
- 메타휴리스틱 알고리즘은 전역 최적해를 보장하지 않는다.
- CP-SAT은 시간 제한 내 최적성을 증명하지 못할 수 있다.
- 알고리즘 추천 결과는 실험 조건과 실행 환경에 의존한다.
- 실제 의료 시스템으로 활용하기 위한 임상적 검증은 수행하지 않았다.

## Author

Minju Im (@imminjudev)

Graduation Project / Optimization and Algorithm Research