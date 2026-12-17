#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bin=${1:-build/release}
out=${2:-benchmarks/results/$(date -u +%Y%m%d-%H%M%S)}
mkdir -p "$out"
exec python3 scripts/matrix.py "$bin" "$out"
