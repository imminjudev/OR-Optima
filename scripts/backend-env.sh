#!/usr/bin/env bash

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then

    echo "Use: source scripts/backend-env.sh"
    exit 1

fi

export OROPTIMA_PROJECT_ROOT="$(cd \
    "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

export OROPTIMA_PYTHON="${OROPTIMA_PYTHON:-$HOME/.venvs/oroptima/bin/python}"

export OROPTIMA_DB_USERNAME="${OROPTIMA_DB_USERNAME:-oroptima}"

export OROPTIMA_TEST_DB_URL="${OROPTIMA_TEST_DB_URL:-jdbc:mysql://127.0.0.1:3306/oroptima_test}"

if [[ -z "${OROPTIMA_DB_PASSWORD:-}" ]]; then

    read -rsp "MySQL Password: " OROPTIMA_DB_PASSWORD

    echo

fi

export OROPTIMA_DB_PASSWORD

echo "[SUCCESS] OR-Optima environment configured."

echo "Project root : $OROPTIMA_PROJECT_ROOT"

echo "Python       : $OROPTIMA_PYTHON"

echo "DB user      : $OROPTIMA_DB_USERNAME"