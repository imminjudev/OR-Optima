# OR-Optima

Dynamic Operating Room Scheduling Optimization System

동적 수술실 스케줄링 최적화 시스템

## 1. 프로젝트 개요

OR-Optima는 제한된 수술실, 의료진 및 의료 장비를 효율적으로 배정하기 위한 수술 일정 최적화 연구 플랫폼이다.

다양한 스케줄링 알고리즘과 메타휴리스틱 알고리즘을 구현하고, 동적 환경에서의 일정 안정성 및 최적화 성능을 정량적으로 분석하는 것을 목적으로 한다.

본 프로젝트는 합성 데이터를 사용하는 연구용 시뮬레이션 시스템이며 실제 의료적 판단이나 환자의 수술 일정을 결정하는 용도로 사용하지 않는다.

## 2. 연구 목표

- 수술실 자원 배정 최적화
- 알고리즘별 최적화 성능 비교
- 의료진 초과근무 시간 최소화
- 환자 대기시간 최소화
- 응급 수술 발생에 따른 동적 재스케줄링
- 수술시간 불확실성에 대한 강건성 분석
- 멀티스레드 기반 최적화 연산 가속

## 3. 주요 알고리즘

- First In First Out (FIFO)
- Shortest Processing Time (SPT)
- Priority Scheduling
- Greedy Algorithm
- Simulated Annealing (SA)
- Genetic Algorithm (GA)
- Local Search
- Constraint Programming (CP-SAT)
- Monte Carlo Simulation
- Discrete Event Simulation

## 4. 기술 스택

| Component | Technology |
|---|---|
| Optimization Engine | C++20 |
| Build System | CMake |
| Testing | CTest |
| Research Module | Python, OR-Tools |
| Backend | Spring Boot MVC |
| Database | MySQL |
| Frontend | HTML, CSS, JavaScript |
| Data Format | JSON |

## 5. 프로젝트 구조

- engine: C++ 최적화 엔진 및 테스트
- research: 정확해법 및 연구 실험
- backend: REST API 서버
- frontend: 웹 인터페이스 및 시각화
- data: 합성 데이터 및 실험 시나리오
- docs: 시스템 설계 및 연구 문서

## 6. 평가 지표

- Operating Room Utilization
- Idle Time
- Overtime
- Patient Waiting Time
- Emergency Waiting Time
- Schedule Stability
- Objective Function
- Optimality Gap
- Execution Time
- Parallel Speedup
- Constraint Violation

## 7. 개발 현황

- [x] Phase 01. Project Initialization
- [x] Phase 02. Problem Modeling
- [x] Phase 03. Data Generation
- [x] Phase 04. Scheduling Core
- [x] Phase 05. Baseline Algorithms
- [x] Phase 06. Exact Optimization
- [x] Phase 07. Simulated Annealing
- [x] Phase 08. Genetic Algorithm
- [ ] Phase 09. Backend Development
- [ ] Phase 10. Frontend Development
- [ ] Phase 11. Dynamic Rescheduling
- [ ] Phase 12. Stochastic Simulation
- [ ] Phase 13. Parallel Computing
- [ ] Phase 14. Research Benchmark
- [ ] Phase 15. Final Integration
- [ ] Phase 16. Documentation

## 8. Project Status

Under Development

Version: 0.8.0

## Scheduling Core

- Resource calendar management
- Interval overlap detection
- Medical resource constraint validation
- Continuous work limit validation
- Serial schedule generation
- Earliest feasible start search
- Fixed operating room assignment
- Partial schedule handling
- Schedule performance metrics
- Weighted objective evaluation
- Problem-dependent unassigned surgery penalty

## Baseline Scheduling Algorithms

- First In First Out (FIFO)
- Shortest Processing Time (SPT)
- Emergency Priority Scheduling
- Greedy Local Search
- Adjacent Swap Neighborhood
- Configurable Candidate Evaluation Budget
- Common Scheduler Interface
- Scheduler Factory
- CSV Benchmark Export
- High-Resolution Execution Time Measurement
- Debug and Release Build Configuration

## Exact Optimization

- Google OR-Tools CP-SAT
- Optional Interval Scheduling
- Medical Resource Constraints
- Circuit-Based Continuous Work Constraints
- Weighted Objective Optimization
- Best Objective Bound
- Cross-Language Solution Verification
- Optimality Gap Analysis
- Automated Exact Solver Benchmark
- Dataset SHA-256 Fingerprinting
- CSV Research Result Export

## Simulated Annealing

- Priority-based Initial Solution
- Swap Neighborhood Operator
- Insert Neighborhood Operator
- Reverse Neighborhood Operator
- Metropolis Acceptance Criterion
- Geometric Cooling Schedule
- Configurable Evaluation Budget
- Best Solution Tracking
- Deterministic Random Seed
- Convergence Trace Export
- Parameter Sensitivity Experiments

## Genetic Algorithm

- Permutation-based Chromosome
- Operating Room Assignment Genes
- Population Initialization
- Tournament Selection
- Order Crossover (OX)
- Room Gene Crossover
- Swap, Insert and Reverse Mutation
- Elitism
- Hybrid Genetic Algorithm with Local Search
- Configurable Evaluation Budget
- Convergence Trace Export
- Integrated Optimization Benchmark
- GA and Local Search Ablation Study