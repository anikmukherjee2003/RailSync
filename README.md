# RailSync

RailSync is a C++20 railway reservation server for Linux. It supports concurrent TCP clients, group reservations, segment-based seat reuse and automatic waitlist promotion.

[Architecture and configuration](docs/architecture.md) · [TCP protocol](docs/protocol.md) · [Benchmark results](docs/benchmarking.md)

## Build and run

Run from the repository root on Ubuntu or WSL2. The setup script installs the compiler, CMake, SQLite, libsodium, nlohmann/json, Google Test and Python 3.

```bash
bash scripts/setup.sh
bash scripts/run_tests.sh release
./build/release/railsync_server --seed
```

In a second terminal, run `./build/release/railsync_client`. Register and sign in to search the sample timetable from `HWH` to `DHN` on `2030-01-15`.

The server reads [config/server.json](config/server.json) and defaults to `127.0.0.1:7575`. Use `--seed` on a fresh database to load the sample timetable. Under WSL2, keep the database on the Linux filesystem outside synced folders. **Keep the server on loopback.** The TCP connection carries credentials without TLS.

## Administration

Create an administrator once, using the same configuration as the server. The command reads the password from standard input and exits.

```bash
read -rsp 'Admin password (10+ bytes) ' pw && echo
printf '%s\n' "$pw" | ./build/release/railsync_server --admin manager
unset pw
```

Sign in as `manager` to manage trains, schedules, coaches and fares or inspect server metrics.

## Tests and benchmarks

```bash
bash scripts/run_tests.sh asan
bash scripts/run_tests.sh tsan
bash scripts/run_benchmarks.sh build/release
```

The concurrency suite checks that exactly one of 100 competing requests gets the last seat. The [TCP benchmark](docs/benchmarking.md) covers five workloads with up to 500 clients and 4–32 workers. Tests and benchmarks use isolated databases.

[MIT License](LICENSE)
