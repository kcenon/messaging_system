#!/usr/bin/env bash
# Continuous soak driver for messaging_system (Tier A CI diagnostic & Tier B 24h Docker soak).
# Cycles core message, queue, topic router, bus, and broker unit tests until SIGTERM/SIGINT.
set -euo pipefail
trap '' PIPE

BUILD_DIR="${1:-build-soak}"

find_bin() {
  local name="$1"
  for candidate in "${BUILD_DIR}/bin/${name}" "${BUILD_DIR}/test/unit/core/${name}"; do
    if [[ -x "${candidate}" ]]; then
      echo "${candidate}"
      return 0
    fi
  done
  echo "Error: soak binary not found: ${name} in ${BUILD_DIR}" >&2
  return 2
}

BINS=(
  "$(find_bin test_message)"
  "$(find_bin test_message_queue)"
  "$(find_bin test_topic_router)"
  "$(find_bin test_message_bus)"
  "$(find_bin test_message_broker)"
)

STOP=0
CHILD_PID=""
handle_stop() {
  STOP=1
  if [[ -n "${CHILD_PID}" ]]; then
    kill -TERM "${CHILD_PID}" 2>/dev/null || true
  fi
}
trap handle_stop TERM INT

run_step() {
  local step_log
  step_log="$(mktemp)"
  "$@" > "${step_log}" 2>&1 &
  CHILD_PID=$!
  local rc=0
  wait "${CHILD_PID}" || rc=$?
  CHILD_PID=""
  if [[ "${STOP}" -ne 0 ]]; then
    rm -f "${step_log}"
    return 0
  fi
  if [[ "${rc}" -ne 0 ]]; then
    echo "[soak] step failed (rc=${rc}): $*" >&2
    cat "${step_log}" >&2
  fi
  rm -f "${step_log}"
  return "${rc}"
}

ITER=0
while [[ "${STOP}" -eq 0 ]]; do
  ITER=$((ITER + 1))
  for bin in "${BINS[@]}"; do
    run_step "${bin}"
    [[ "${STOP}" -ne 0 ]] && break
  done
  if (( ITER % 10 == 0 )); then
    echo "[soak] completed ${ITER} iterations"
  fi
done

echo "[soak] clean shutdown after ${ITER} iterations"
exit 0
