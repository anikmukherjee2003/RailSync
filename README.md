# RailSync 1.0

A C++20 railway reservation server for Linux and WSL2. Two passengers can share a physical seat on adjacent legs. A party either holds every required segment for every passenger or waits together. The same service handles the interactive terminal, scriptable client and TCP load generator.

[Implementation report](REPORT.md) · [Learning guide](docs/learning_guide.md) · [Protocol](docs/protocol.md) · [Benchmarks](docs/benchmarking.md) · [Interview practice](docs/interview_questions.md)

## Run locally

For the verified WSL workspace, set `bin=build` in Bash and skip directly to the private demo configuration below. The existing Linux binaries are ignored by Git. For a new checkout, build them first.

Use Ubuntu with GCC supporting C++20, CMake 3.22+, SQLite 3.38+, nlohmann/json 3.10+, libsodium, Google Test and Python 3. Python's standard library drives external tests and measurements. Run commands from the repository root. Under WSL prefer a checkout and database on the Linux filesystem. A synced Windows folder is a poor location for a live WAL database.

```bash
bash scripts/setup.sh                  # apt, requires sudo
bash scripts/run_tests.sh release      # configures, builds and runs CTest
bin=build/release
```

Alternatively use a single build directory.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
bin=build
```

Create a private demo configuration. This keeps the live database outside the checkout. Use a fresh directory for an independent experiment.

```bash
demo=$(mktemp -d "$HOME/railsync.XXXXXX")
echo "$demo"
sed "s|railsync.db|$demo/railsync.db|" config/server.json > "$demo/server.json"
read -rsp 'Choose admin password (10+ bytes) ' pw && echo
printf '%s\n' "$pw" | "$bin/railsync_server" --config "$demo/server.json" --seed --admin manager
unset pw
"$bin/railsync_server" --config "$demo/server.json"
```

Wait for `READY 7575`. In another terminal, from the same repository, run `./build/release/railsync_client` or `./build/railsync_client` for the single-directory build. Register a passenger and log in. Sign in as `manager` for menu 11. Log out to revoke the current token. Exit alone leaves the session valid until expiry.

The server also runs with no flags using [config/server.json](config/server.json). It creates the schema at startup. `--init` exits after initialization. `--seed` loads the synthetic data once per database. Use it on a fresh database because the demo uses fixed identifiers. `--admin USER` creates a local admin from one line of stdin and exits. No credentials are shipped. Keep the config path for subsequent restarts. Press Ctrl+C to shut down.

## Five-minute exercise

Search `HWH` to `DHN` on `2030-01-15`. Journey 1 is the Damodar Express. Check route `RS101` to see Howrah, Barddhaman, Durgapur, Asansol and Dhanbad. Enter the station codes exactly. For the following requests choose journey 1 and class `CC`.

| Step | Passenger | Leg | Expected on an unused dataset |
|---|---|---|---|
| 1 | Mira Roy | HWH to DGR | Coach C1, seat 1 |
| 2 | Asha Das | DGR to DHN | Same seat, no shared segment |
| 3 | Nikhil Sen | BWN to ASN | Waitlisted at position 1 |
| 4 | Cancel Mira's PNR | | Nikhil still waits on DGR to ASN |
| 5 | Cancel Asha's PNR | | Check Nikhil's PNR for automatic promotion |

Class `SL` has four seats on journey 1. Book three passengers, then two more. The second party waits even with a seat free. Cancel the first PNR and check the second. The integration suite demonstrates one hundred clients contending for the single CC seat.

## Test and measure

```bash
bash scripts/run_tests.sh asan
bash scripts/run_tests.sh tsan
bash scripts/run_benchmarks.sh build/release
# Shorter run with isolated demo databases
WORKERS="4 8" CLIENTS="1 10" REQUESTS=200 bash scripts/run_benchmarks.sh build/release
```

Tests and benchmark scripts create and clean their own temporary databases. They never target the interactive demo. To discard a manual demo, stop its server, check the path printed above and remove only that directory's `railsync.db`, `railsync.db-wal` and `railsync.db-shm` if present. Reinitialize with `--seed`.

## Study the implementation

- [Architecture](docs/architecture.md) explains boundaries, configuration and request flow.
- [Database](docs/database.md) describes schema constraints and allocation costs.
- [Concurrency](docs/concurrency.md) covers queue pressure, lock ownership and waiting policy.
- [Limitations](docs/limitations.md) describes trust assumptions and future work.
- [Progress journal](PROGRESS.md) records implementation and verification milestones.

Keep this demo on loopback. The wire carries credentials in clear text. Use synthetic data only.
