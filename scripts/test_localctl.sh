#!/usr/bin/env bash

set -Eeuo pipefail

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

LOCALCTL="$HERE/localctl.sh"

TMP="$(mktemp -d)"

trap 'rm -rf -- "$TMP"' EXIT


# ========================================
# Test Helpers
# ========================================

expect_fail() {

    if "$@" >"$TMP/out" 2>&1; then

        printf '[FAIL] Unexpected success: %s\n' "$*" >&2

        exit 1

    fi
}


# ========================================
# Syntax and Help
# ========================================

bash -n "$LOCALCTL"

bash "$LOCALCTL" help >"$TMP/out"

grep -q 'doctor' "$TMP/out"

echo '[PASS] Syntax and help'


# ========================================
# Invalid Arguments
# ========================================

expect_fail bash "$LOCALCTL" invalid-command

expect_fail env \
    OROPTIMA_PORT=65536 \
    bash "$LOCALCTL" health

grep -q 'Invalid OROPTIMA_PORT' "$TMP/out"

expect_fail env \
    OROPTIMA_PORT=8080 \
    OROPTIMA_BIND_ADDRESS=192.0.2.1 \
    bash "$LOCALCTL" health

grep -q 'Invalid OROPTIMA_BIND_ADDRESS' "$TMP/out"

echo '[PASS] Invalid command, port, and bind address'


# ========================================
# Mock Health Responses
# ========================================

mkdir -p "$TMP/bin"

cat > "$TMP/bin/curl" <<'MOCK'
#!/usr/bin/env bash

case "${MOCK_HEALTH:-up}" in

    up)

        printf '%s\n' \
            '{"status":"UP","databaseIntegrated":true,"engineIntegrated":true}'

        ;;

    degraded)

        printf '%s\n' \
            '{"status":"DEGRADED","databaseIntegrated":true,"engineIntegrated":false}'

        ;;

    inconsistent)

        printf '%s\n' \
            '{"status":"UP","databaseIntegrated":false,"engineIntegrated":true}'

        ;;

    malformed)

        printf '%s\n' 'not-json'

        ;;

    offline)

        exit 7

        ;;

esac
MOCK

chmod +x "$TMP/bin/curl"

export PATH="$TMP/bin:$PATH"

export OROPTIMA_PORT=8080

export OROPTIMA_BIND_ADDRESS=127.0.0.1


# ========================================
# Healthy Response
# ========================================

MOCK_HEALTH=up \
    bash "$LOCALCTL" health >"$TMP/out"

grep -q '"status": "UP"' "$TMP/out"

echo '[PASS] Healthy response'


# ========================================
# Unhealthy Responses
# ========================================

for mode in \
    degraded \
    inconsistent \
    malformed \
    offline
do

    expect_fail env \
        MOCK_HEALTH="$mode" \
        bash "$LOCALCTL" health

done

echo '[PASS] Unhealthy, malformed, and offline responses'


# ========================================
# Existing Research Protection
# ========================================

FAKE="$TMP/project"

mkdir -p \
    "$FAKE/scripts" \
    "$FAKE/data/results/phase16/benchmarks/pilot"

cp "$LOCALCTL" \
    "$FAKE/scripts/localctl.sh"

printf '{}\n' > \
    "$FAKE/data/results/phase16/benchmarks/pilot/config.json"

for tool in \
    cmake \
    c++ \
    ctest \
    mvn
do

    printf '#!/usr/bin/env bash\nexit 99\n' > \
        "$TMP/bin/$tool"

    chmod +x "$TMP/bin/$tool"

done

cat > "$TMP/bin/java" <<'MOCK'
#!/usr/bin/env bash

echo '    java.specification.version = 21' >&2
MOCK

chmod +x "$TMP/bin/java"

expect_fail env \
    OROPTIMA_PYTHON="$TMP/missing-python" \
    bash "$FAKE/scripts/localctl.sh" setup

grep -q \
    'Existing experiment configuration' \
    "$TMP/out"

echo '[PASS] Existing experiment protection'


# ========================================
# Running Pipeline Protection
# ========================================

exec 9>>"$FAKE/data/results/phase16/pipeline/.full.lock"

flock -n 9

expect_fail env \
    OROPTIMA_PYTHON="$TMP/missing-python" \
    bash "$FAKE/scripts/localctl.sh" setup

grep -q \
    'Full pipeline is running' \
    "$TMP/out"

flock -u 9

exec 9>&-

echo '[PASS] Running experiment lock protection'

echo '[SUCCESS] Local control smoke tests passed'