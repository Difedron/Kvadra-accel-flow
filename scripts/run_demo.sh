#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
LOG_DIR="${ROOT_DIR}/demo_logs"
CMAKE_BIN="${CMAKE_BIN:-cmake}"

# На macOS CMake часто доступен только внутри CLion, поэтому demo-скрипт умеет
# найти bundled-версию без изменения PATH.
if ! command -v "${CMAKE_BIN}" >/dev/null 2>&1; then
  CLION_CMAKE="/Applications/CLion.app/Contents/bin/cmake/mac/aarch64/bin/cmake"
  if [[ -x "${CLION_CMAKE}" ]]; then
    CMAKE_BIN="${CLION_CMAKE}"
  else
    printf 'cmake was not found. Set CMAKE_BIN=/path/to/cmake and retry.\n' >&2
    exit 1
  fi
fi

mkdir -p "${BUILD_DIR}" "${LOG_DIR}"

"${CMAKE_BIN}" -S "${ROOT_DIR}" -B "${BUILD_DIR}"
"${CMAKE_BIN}" --build "${BUILD_DIR}" -j

"${BUILD_DIR}/accel_server" --config "${ROOT_DIR}/configs/server.conf" \
  > "${LOG_DIR}/server.log" 2>&1 &
SERVER_PID=$!

cleanup() {
  if [[ -n "${NODE_B_PID:-}" ]]; then
    kill "${NODE_B_PID}" 2>/dev/null || true
  fi
  if [[ -n "${SERVER_PID:-}" ]]; then
    kill "${SERVER_PID}" 2>/dev/null || true
  fi
}
trap cleanup EXIT

sleep 1

"${BUILD_DIR}/accel_node_b" --config "${ROOT_DIR}/configs/node_b.conf" \
  > "${LOG_DIR}/node_b.log" 2>&1 &
NODE_B_PID=$!

sleep 1

"${BUILD_DIR}/accel_node_a" \
  --config "${ROOT_DIR}/configs/node_a.conf" \
  --samples 200 \
  --log_file "${LOG_DIR}/accel_module.log" \
  > "${LOG_DIR}/node_a.log" 2>&1

printf 'Demo finished. Logs are in %s\n' "${LOG_DIR}"
