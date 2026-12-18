# OR-Optima Deployment Guide

## 1. Deployment Environment

OR-Optima는 Linux 또는 Windows WSL 환경에서의
연구용 로컬 배포를 지원한다.

### Required Software

- C++20 Compiler
- CMake
- nlohmann/json
- Java 21
- Maven
- MySQL
- Python
- Google OR-Tools

## 2. System Dependencies

Debian/Ubuntu 계열의 신규 환경에서는
필요한 시스템 패키지를 설치한다.

```bash
sudo apt update

sudo apt install \
    build-essential \
    cmake \
    nlohmann-json3-dev \
    openjdk-21-jdk \
    maven \
    python3 \
    python3-venv \
    curl \
    util-linux \
    mysql-server
```

배포판에서 제공하지 않는 패키지는
해당 배포판의 지원되는 설치 방법을 사용한다.

## 3. MySQL Configuration

WSL 내부에 MySQL 서버를 설치한 경우:

```bash
sudo service mysql start
```

신규 환경에서 MySQL 관리자 계정으로 접속한다.

```bash
sudo mysql
```

다음 데이터베이스를 생성한다.

```sql
CREATE DATABASE IF NOT EXISTS oroptima
    CHARACTER SET utf8mb4;

CREATE DATABASE IF NOT EXISTS oroptima_test
    CHARACTER SET utf8mb4;
```

신규 사용자 계정이 필요한 경우에만 생성한다.

아래 CHANGE_THIS_PASSWORD를 원하는 비밀번호로
변경한 뒤 실행한다.

```sql
CREATE USER 'oroptima'@'localhost'
    IDENTIFIED BY 'CHANGE_THIS_PASSWORD';

GRANT ALL PRIVILEGES ON oroptima.*
    TO 'oroptima'@'localhost';

GRANT ALL PRIVILEGES ON oroptima_test.*
    TO 'oroptima'@'localhost';
```

기존 사용자의 계정과 비밀번호를 변경하거나
기존 데이터베이스를 삭제할 필요는 없다.

운영 및 테스트 데이터베이스는 서로 구분한다.

## 4. Local Control Script

스크립트 사용 방법:

```bash
bash scripts/localctl.sh help
```

| Command | Description |
|---|---|
| doctor | 실행 환경 점검 |
| setup | Python 환경 및 빌드 |
| test | 전체 시스템 테스트 |
| start | 서버 실행 |
| health | 시스템 연결 상태 확인 |

## 5. Setup

신규 설치 환경에서는 다음 명령을 실행한다.

```bash
bash scripts/localctl.sh setup
```

Setup 작업은 다음을 수행한다.

- 시스템 의존성 검사
- Python 가상환경 검사 및 필요한 패키지 설치
- C++ Release 실행 파일 검사 및 필요한 경우 빌드
- Spring Boot JAR 빌드

기존 Release 실행 파일은 자동으로 재빌드하지 않는다.

소스코드를 변경하여 엔진의 재빌드가 필요한 경우
기존 연구 결과를 보존하고 별도의 실험 설정으로 진행한다.

기본 Phase 16 파이프라인이 실행 중이거나
기존 실험 설정이 존재하는 경우 Python 환경 및
엔진의 자동 변경을 제한한다.

## 6. Environment Variables

| Variable | Default |
|---|---|
| OROPTIMA_VENV | ~/.venvs/oroptima |
| OROPTIMA_PYTHON | 가상환경의 bin/python |
| OROPTIMA_DB_URL | jdbc:mysql://127.0.0.1:3306/oroptima |
| OROPTIMA_TEST_DB_URL | jdbc:mysql://127.0.0.1:3306/oroptima_test |
| OROPTIMA_DB_USERNAME | oroptima |
| OROPTIMA_DB_PASSWORD | 사용자 입력 |
| OROPTIMA_PORT | 8080 |
| OROPTIMA_BIND_ADDRESS | 127.0.0.1 |

비밀번호를 환경 변수로 제공하지 않은 경우
스크립트가 대화형으로 입력을 요청한다.

실제 비밀번호를 Git 저장소에 저장하지 않는다.

## 7. Environment Check

```bash
bash scripts/localctl.sh doctor
```

필요한 명령어, Java 버전, Python 패키지,
엔진 실행 파일 및 백엔드 JAR를 검사한다.

## 8. Testing

```bash
bash scripts/test_localctl.sh
```

위 테스트는 모의 응답을 이용하며,
실제 MySQL 연결이나 서버 실행을 요구하지 않는다.

전체 시스템 테스트:

```bash
bash scripts/localctl.sh test
```

전체 테스트는 별도의 테스트 데이터베이스를 사용한다.

## 9. Start Application

```bash
bash scripts/localctl.sh start
```

기본 주소:

```text
http://127.0.0.1:8080/
```

서버는 포그라운드에서 실행된다.

종료하려면 실행 중인 터미널에서 Ctrl+C를 누른다.

## 10. WSL Browser Access

Windows 브라우저에서 localhost 접근이 되지 않는 경우
WSL IP 주소를 확인할 수 있다.

```bash
hostname -I
```

신뢰할 수 있는 로컬 환경에서 WSL IP 주소를 통한
접속이 필요한 경우 다음과 같이 실행한다.

```bash
OROPTIMA_BIND_ADDRESS=0.0.0.0 \
    bash scripts/localctl.sh start
```

Windows 브라우저에서 WSL IP 주소의 8080 포트에 접속한다.

이 설정은 모든 인터페이스에서 연결을 허용하므로
외부 인터넷에 공개하거나 포트 포워딩하지 않는다.

## 11. Health Check

서버 실행 중 별도의 터미널에서 다음 명령을 실행한다.

```bash
bash scripts/localctl.sh health
```

정상 기준:

- status: UP
- engineIntegrated: true
- databaseIntegrated: true

서버에 접근할 수 없거나 구성 요소가 정상 동작하지 않는 경우
종료 코드는 0이 아닌 값으로 반환된다.

## 12. Research Reproducibility

Full 실험 수행 중에는 다음 작업을 피한다.

- Release 엔진 재빌드
- Python 패키지 버전 변경
- 실험 설정 변경
- 기존 실험 결과 삭제

실험 조건이 변경되었다면 기존 결과와 혼합하지 않고
별도의 결과 디렉터리를 사용한다.

사용자 지정 실험 출력 경로 또는 개별 실행 스크립트의
동시 실행은 수동으로 관리해야 한다.

## 13. Security and Limitations

본 배포는 연구 및 교육용 로컬 환경을 대상으로 한다.

- 실제 환자 정보를 사용하지 않는다.
- 운영 환경에 필요한 인증 및 접근 제어를 별도로 구축해야 한다.
- MySQL 관리자 계정을 애플리케이션 계정으로 사용하지 않는다.
- 비밀번호를 저장소에 포함하지 않는다.
- 공개 인터넷 배포를 전제로 하지 않는다.