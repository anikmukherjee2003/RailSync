# RailSync

RailSync is a C++20 railway reservation server for Linux and WSL2. Passengers can search dated services, check availability, book a group under one PNR, cancel tickets and view their booking history.

A seat assigned from A to C can serve another passenger from C to E. A party that cannot get seats for its entire trip waits together. Cancellation automatically promotes eligible parties in booking order.

## Architecture

```mermaid
flowchart LR
    C[CLI clients] -->|Framed JSON over TCP| L[POSIX listener]
    L --> Q[Bounded queue]
    Q --> W[Fixed worker pool]
    W --> D[Dispatcher and authentication]
    D --> T[Train catalog]
    D --> R[Reservation engine]
    T --> S[(SQLite WAL)]
    R --> S
```

Each worker owns a SQLite connection and processes one TCP connection at a time. Workers can handle requests and read snapshots concurrently. **SQLite permits only one writer at a time**, even for unrelated journeys. Booking and cancellation acquire that writer slot with `BEGIN IMMEDIATE` before inspecting inventory. They commit all changes together or roll back.

The [schema](database/schema.sql) separates a train's timetable from its dated journeys, coaches and seats. Each booking groups passengers. The allocation key `(journey, seat, segment)` prevents two passengers from holding the same seat on the same leg.

[Server configuration](docs/architecture.md) · [Protocol](docs/protocol.md) · [Concurrency](docs/concurrency.md) · [Database design](docs/database.md)

## Build and run

Use a Linux filesystem for the checkout and live database. The [Ubuntu setup script](scripts/setup.sh) lists the required packages. Building requires a C++20 compiler, CMake 3.22+, SQLite 3.38+, libsodium and nlohmann/json 3.10+. Tests use Google Test and Python 3.

From the repository root, build and test the release, then start the server with a fresh sample database.

```bash
bash scripts/run_tests.sh release
run=$(mktemp -d "$HOME/railsync.XXXXXX")
sed -e 's/"port": 7575/"port": 0/' -e "s|railsync.db|$run/railsync.db|" config/server.json > "$run/server.json"
echo "$run"
./build/release/railsync_server --config "$run/server.json" --seed
```

Port 0 selects a free loopback port. In another terminal, enter the port printed after `READY`.

```bash
read -rp 'Server port > ' port
./build/release/railsync_client --port "$port"
```

Register, log in and search `HWH` to `DHN` on `2030-01-15`. Journey 1 has a single `CC` seat and four `SL` seats. Stop the server with Ctrl+C. Reuse the printed directory and its `server.json` to keep bookings across restarts. A fresh directory gets a new database. The [admin commands](docs/architecture.md#access-control) support station creation, train creation with an ordered timetable, and dated journeys with seat capacity and fares.

## Tests

The release command runs both Google Test and TCP integration checks. Both layers verify that 100 simultaneous requests for the last seat yield one confirmed and 99 waitlisted bookings. The sanitizer presets run the same suites in independent build directories.

```bash
bash scripts/run_tests.sh asan
bash scripts/run_tests.sh tsan
```

## TCP benchmark

The [benchmark runner](scripts/run_benchmarks.sh) creates a fresh server and seeded database for every trial. The [45 recorded trials](benchmarks/results/core/tcp.csv) completed 90,000 requests with zero failed requests.

At 100 clients, each workload ran three times with 2,000 attempts per trial. The table shows median throughput and latency statistics across those runs. Booking counts are per trial.

| Workload | Requests/s | Mean ms | p95 ms | Confirmed | Waitlisted |
|---|---:|---:|---:|---:|---:|
| search | 1946.06 | 49.92 | 55.67 | 0 | 0 |
| booking | 767.25 | 121.69 | 164.22 | 216 | 1784 |
| hot | 879.49 | 103.35 | 137.25 | 1 | 1999 |

Search reads the timetable and availability. Booking alternates between two journeys. Hot targets the same single seat for every request. A waitlisted ticket counts as a completed request. The [benchmark report](docs/benchmarking.md) covers all five client counts and the measurement environment.

## Limitations

- The TCP protocol has no TLS. Use loopback and disposable credentials.
- Each active connection occupies a worker. Frame deadlines limit idle connections, but long requests and SQLite write contention can delay others.
- A large waiting party can be bypassed when only smaller groups fit. Group tickets do not guarantee adjacent seats.
- The schedule uses the train's origin date. Published routes are fixed, and the server does not enforce departure cutoffs.
- The measurements use local TCP and memory-backed storage. Disk latency and remote networks can change the results.

[MIT License](LICENSE)
