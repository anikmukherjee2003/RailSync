#!/usr/bin/env bash
set -euo pipefail
sudo apt-get update
sudo apt-get install -y build-essential cmake git libsqlite3-dev libsodium-dev nlohmann-json3-dev libgtest-dev python3 time
