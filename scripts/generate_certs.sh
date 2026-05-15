#!/usr/bin/env bash
set -euo pipefail

OUT_DIR="${1:-certs}"
DAYS="${DAYS:-825}"

mkdir -p "${OUT_DIR}"

openssl genrsa -out "${OUT_DIR}/ca.key" 4096
openssl req -x509 -new -nodes \
  -key "${OUT_DIR}/ca.key" \
  -sha256 \
  -days "${DAYS}" \
  -subj "/CN=Accel Flow Local CA" \
  -out "${OUT_DIR}/ca.crt"

create_cert() {
  local name="$1"
  local cn="$2"

  openssl genrsa -out "${OUT_DIR}/${name}.key" 2048
  openssl req -new \
    -key "${OUT_DIR}/${name}.key" \
    -subj "/CN=${cn}" \
    -out "${OUT_DIR}/${name}.csr"
  openssl x509 -req \
    -in "${OUT_DIR}/${name}.csr" \
    -CA "${OUT_DIR}/ca.crt" \
    -CAkey "${OUT_DIR}/ca.key" \
    -CAcreateserial \
    -out "${OUT_DIR}/${name}.crt" \
    -days "${DAYS}" \
    -sha256
}

create_cert "server" "accel-server"
create_cert "node_a" "accel-node-a"
create_cert "node_b" "accel-node-b"

printf 'Certificates written to %s\n' "${OUT_DIR}"
