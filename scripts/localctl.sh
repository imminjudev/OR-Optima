#!/usr/bin/env bash

set -Eeuo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

BUILD="$ROOT/engine/build-release"

JAR="$ROOT/backend/target/oroptima-backend-0.9.0-SNAPSHOT.jar"

VENV="${OROPTIMA_VENV:-$HOME/.venvs/oroptima}"

PYTHON="${OROPTIMA_PYTHON:-$VENV/bin/python}"

PHASE16="$ROOT/data/results/phase16"

PORT="${OROPTIMA_PORT:-8080}"

BIND="${OROPTIMA_BIND_ADDRESS:-127.0.0.1}"


# ========================================
# Engine Executables
# ========================================

ENGINE_APPS=(
    oroptima_generate
    oroptima_solve
    oroptima_verify_exact
    oroptima_reschedule
    oroptima_simulate
)


# ========================================
# Logging
# ========================================

info() {
    printf '[INFO] %s\n' "$*"
}

die() {
    printf '[FAIL] %s\n' "$*" >&2
    exit 1
}


# ========================================
# Help
# ========================================

usage() {

    cat <<'EOF'
Usage: bash scripts/localctl.sh COMMAND

  doctor  Check local dependencies and built artifacts
  setup   Prepare Python, build missing engine, build backend
  test    Run C++, research and backend tests against test DB
  start   Start Spring Boot in the foreground
  health  Check backend, database and engine health
  help    Show this help
EOF
}


# ========================================
# Environment Validation
# ========================================

need() {

    command -v "$1" >/dev/null 2>&1 ||
        die "Missing command: $1"
}


check_java() {

    need java

    local version

    version="$(
        java -XshowSettings:properties -version 2>&1 |
        sed -n 's/^[[:space:]]*java.specification.version = //p'
    )"

    [[ "$version" =~ ^[0-9]+$ ]] &&
        (( version >= 21 )) ||

        die "Java 21 or newer required (found: $version)"
}


check_port() {

    [[ "$PORT" =~ ^[1-9][0-9]{0,4}$ ]] &&
        (( PORT <= 65535 )) ||

        die "Invalid OROPTIMA_PORT"

    [[ "$BIND" == "127.0.0.1" ||
       "$BIND" == "0.0.0.0" ]] ||

        die "Invalid OROPTIMA_BIND_ADDRESS"
}


# ========================================
# Engine Validation
# ========================================

engine_ready() {

    local name

    for name in "${ENGINE_APPS[@]}"; do

        [[ -x "$BUILD/$name" ]] ||
            return 1

    done
}


# ========================================
# Python Validation
# ========================================

python_ready() {

    [[ "$PYTHON" == /* && -x "$PYTHON" ]] ||
        return 1

    local wanted

    wanted="$(
        sed -n 's/^ortools==//p' \
            "$ROOT/research/requirements.txt"
    )"

    [[ -n "$wanted" ]] ||
        return 1

    "$PYTHON" - "$wanted" <<'PY'
import sys
import ortools

from ortools.sat.python import cp_model

import numpy
import pandas
import scipy
import matplotlib

if ortools.__version__ != sys.argv[1]:
    raise SystemExit(
        f"OR-Tools mismatch: "
        f"{ortools.__version__} != {sys.argv[1]}"
    )
PY
}


check_runtime() {

    check_java

    check_port

    engine_ready ||
        die "Required engine executables missing; run setup"

    [[ -f "$JAR" ]] ||
        die "Backend JAR missing; run setup"

    python_ready ||
        die "Python environment not ready; run setup"
}


# ========================================
# Database Configuration
# ========================================

prepare_db() {

    export OROPTIMA_PROJECT_ROOT="$ROOT"

    export OROPTIMA_PYTHON="$PYTHON"

    export OROPTIMA_DB_URL="${OROPTIMA_DB_URL:-jdbc:mysql://127.0.0.1:3306/oroptima}"

    export OROPTIMA_TEST_DB_URL="${OROPTIMA_TEST_DB_URL:-jdbc:mysql://127.0.0.1:3306/oroptima_test}"

    export OROPTIMA_DB_USERNAME="${OROPTIMA_DB_USERNAME:-oroptima}"

    if [[ -z "${OROPTIMA_DB_PASSWORD:-}" ]]; then

        [[ -t 0 ]] ||
            die "Set OROPTIMA_DB_PASSWORD before noninteractive execution"

        read -r -s -p "MySQL password: " OROPTIMA_DB_PASSWORD

        printf '\n'

    fi

    [[ -n "$OROPTIMA_DB_PASSWORD" ]] ||
        die "Empty MySQL password"

    export OROPTIMA_DB_PASSWORD
}


# ========================================
# Research Protection
# ========================================

lock_experiments() {

    need flock

    mkdir -p "$PHASE16/pipeline"

    exec {pilot_lock}>>"$PHASE16/pipeline/.pilot.lock"

    flock -n "$pilot_lock" ||
        die "Pilot pipeline is running"

    exec {full_lock}>>"$PHASE16/pipeline/.full.lock"

    flock -n "$full_lock" ||
        die "Full pipeline is running"
}


guard_research() {

    local marker=""

    if [[ -d "$PHASE16" ]]; then

        marker="$(
            find "$PHASE16" \
                -name config.json \
                -type f \
                -print \
                -quit
        )" ||

            die "Cannot inspect existing experiment configuration"

    fi

    if [[ -n "$marker" ]]; then

        die "Existing experiment configuration: refusing automatic engine/Python changes. Preserve the run and use a separate environment or reviewed new experiment."

    fi
}


# ========================================
# Doctor
# ========================================

doctor() {

    local tool

    for tool in \
        cmake \
        c++ \
        ctest \
        mvn \
        java \
        python3 \
        curl \
        flock
    do

        need "$tool"

    done

    check_runtime

    info "Java, engine, Python, JAR: OK"

    info "Database connection is not checked until health/test"
}


# ========================================
# Setup
# ========================================

setup() {

    local tool

    for tool in \
        cmake \
        c++ \
        ctest \
        mvn \
        java \
        python3 \
        curl \
        flock
    do

        need "$tool"

    done

    check_java

    lock_experiments


    # Python Environment

    if ! python_ready; then

        guard_research

        [[ "$PYTHON" == /* ]] ||
            die "Python path must be absolute"

        if [[ ! -x "$PYTHON" ]]; then

            [[ "$PYTHON" == "$VENV/bin/python" ]] ||
                die "Configured Python executable does not exist"

            mkdir -p "$(dirname "$VENV")"

            python3 -m venv "$VENV"

        fi

        "$PYTHON" -c 'import sys; sys.exit(0 if sys.prefix != sys.base_prefix else 1)' ||

            die "Refusing to install into a system Python"

        "$PYTHON" -m pip install \
            -r "$ROOT/research/requirements.txt" \
            numpy \
            pandas \
            scipy \
            matplotlib

        python_ready ||
            die "Python dependency validation failed"

    else

        info "Reusing existing Python environment"

    fi


    # C++ Engine

    if ! engine_ready; then

        guard_research

        cmake \
            -S "$ROOT/engine" \
            -B "$BUILD" \
            -DCMAKE_BUILD_TYPE=Release

        cmake --build "$BUILD" -j "$(nproc)"

        engine_ready ||
            die "Engine build incomplete"

    else

        info "Reusing existing Release engine (no rebuild)"

    fi


    # Spring Boot

    mvn \
        -f "$ROOT/backend/pom.xml" \
        -DskipTests \
        clean package

    [[ -f "$JAR" ]] ||
        die "Backend build incomplete"

    info "Setup complete. Configure MySQL before start/test."
}


# ========================================
# Testing
# ========================================

run_tests() {

    check_runtime

    need mvn

    need ctest

    prepare_db


    # Protect Production Database

    "$PYTHON" - <<'PY'
import os
import re

from urllib.parse import unquote, urlsplit


def db_name(key):

    url = os.environ[key]

    if not url.startswith("jdbc:mysql://"):

        raise SystemExit(
            f"Invalid MySQL JDBC URL: {key}"
        )

    parsed = urlsplit(url[5:])

    name = unquote(
        parsed.path.strip("/")
    )

    if not re.fullmatch(
        r"[A-Za-z0-9_]+",
        name,
    ):

        raise SystemExit(
            f"Missing or invalid database name: {key}"
        )

    return name.lower()


if db_name("OROPTIMA_DB_URL") == db_name("OROPTIMA_TEST_DB_URL"):

    raise SystemExit(
        "Production and test database names must differ"
    )
PY


    # C++ Tests

    ctest \
        --test-dir "$BUILD" \
        --output-on-failure


    # Research Tests

    "$PYTHON" -m unittest discover \
        -s "$ROOT/research/phase16" \
        -p 'test_*.py' \
        -v


    # Backend Tests

    OROPTIMA_DB_URL="$OROPTIMA_TEST_DB_URL" \
        SPRING_DATASOURCE_URL="$OROPTIMA_TEST_DB_URL" \
        SPRING_PROFILES_ACTIVE=test \
        mvn \
            -f "$ROOT/backend/pom.xml" \
            test

    info "All test commands passed"
}


# ========================================
# Start Server
# ========================================

start() {

    check_runtime

    prepare_db

    if [[ "$BIND" == "0.0.0.0" ]]; then

        info "WARNING: listening on every interface; trusted local network only"

    fi

    info "Starting OR-Optima on $BIND:$PORT"

    cd "$ROOT"

    exec java -jar "$JAR" \
        "--server.address=$BIND" \
        "--server.port=$PORT"
}


# ========================================
# Health Check
# ========================================

health() {

    need curl

    need python3

    check_port

    local response

    response="$(
        curl \
            --fail \
            --silent \
            --show-error \
            --max-time 10 \
            "http://127.0.0.1:$PORT/api/system/health"
    )" ||

        die "Health endpoint unreachable or HTTP error"

    printf '%s' "$response" | python3 -c '
import json
import sys

try:
    data = json.load(sys.stdin)

    if not isinstance(data, dict):
        raise ValueError("Expected JSON object")

except ValueError as e:

    print(
        f"[FAIL] Invalid health response: {e}",
        file=sys.stderr
    )

    sys.exit(1)

print(
    json.dumps(
        data,
        indent=2,
        ensure_ascii=False
    )
)

ok = (

    data.get("status") == "UP"

    and data.get("databaseIntegrated") is True

    and data.get("engineIntegrated") is True

)

sys.exit(0 if ok else 1)
'
}


# ========================================
# Command Dispatcher
# ========================================

[[ $# -eq 1 ]] || {
    usage
    exit 2
}

cd "$ROOT"

case "$1" in

    doctor)
        doctor
        ;;

    setup)
        setup
        ;;

    test)
        run_tests
        ;;

    start)
        start
        ;;

    health)
        health
        ;;

    help|-h|--help)
        usage
        ;;

    *)
        usage
        exit 2
        ;;

esac