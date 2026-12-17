# TCP benchmark

[Current CSV](../benchmarks/results/core/tcp.csv) · [Benchmark client](../apps/bench_main.cpp) · [Trial runner](../scripts/matrix.py)

## Reproduction

From the repository root after building the release, run the following command. Choose a new output directory for each invocation. The runner refuses to append to an existing trial file.

```bash
bash scripts/run_benchmarks.sh build/release benchmarks/results/local
```

For an individual run, start a disposable server with `--seed`. The executable registers an account and writes real reservations on its target server. Use the port from the disposable server's `READY` message.

```bash
read -rp 'Benchmark server port > ' port
./build/release/railsync_bench --host 127.0.0.1 --port "$port" --workload hot --clients 100 --requests 100 --csv last-seat.csv
```

The CLI accepts 1–500 clients and a total request count from the client count to 10 million. Each run appends a row to the specified CSV. A failed setup or report returns exit code 1. Any failed requests return exit code 2.

## Measurement conditions

- Ubuntu 26.04 on WSL2, Linux 6.6.114.1, x86-64, Core i5-13420H, 12 logical CPUs visible and 6.6 GiB of RAM. GCC 15.2 release build with SQLite 3.46.1 in WAL mode.
- One host for both processes, IPv4 loopback, temporary databases in Linux `/tmp` on memory-backed tmpfs. The runner used eight workers, a queue of 512, a connection limit of 520 and a 15-second SQLite busy timeout.
- Three passes through all combinations of 1, 10, 50, 100 and 500 clients and three workloads. All 45 trials used fresh seeded databases, 2,000 operations each and no retries. Rows appear in execution order. After shutdown the harness checked database integrity, foreign keys, ticket totals and segment coverage.
- Each client thread issues one request at a time. A latch starts clients together. All use the same authenticated session. Account setup is outside the timed interval. A new connection per request keeps the server's worker pool available to other clients.

| Workload | Operations per trial |
|---|---|
| search | 2,000 timetable and availability searches from HWH to DHN on 2030-01-15 |
| booking | 2,000 one-passenger SL bookings alternating between journeys 2 and 3, with 144 and 72 seats |
| hot | 2,000 one-passenger CC bookings for the only seat on journey 1 |

## Results

All 90,000 attempts completed. They comprised 30,000 searches, 3,255 initial confirmations and 56,745 waitlisted bookings. Each hot trial produced exactly one confirmation. The separate 100-request race in the integration suite checks one confirmation and 99 waitlisted bookings.

Each row shows the median of three trial statistics for each column. Confirmed and waitlisted counts were identical across repetitions. All rows had zero failures. Throughput counts successful replies per elapsed second, including waitlisted replies. Latency covers connection establishment, request and response processing, and network I/O. Each trial uses nearest-rank p95 across all attempts.

| Workload | Clients | Requests/s | Mean ms | p95 ms | Confirmed | Waitlisted |
|---|---:|---:|---:|---:|---:|---:|
| search | 1 | 653.11 | 1.53 | 2.17 | 0 | 0 |
| search | 10 | 2045.84 | 4.82 | 7.66 | 0 | 0 |
| search | 50 | 1971.37 | 25.01 | 30.07 | 0 | 0 |
| search | 100 | 1946.06 | 49.92 | 55.67 | 0 | 0 |
| search | 500 | 1894.97 | 221.79 | 296.91 | 0 | 0 |
| booking | 1 | 661.65 | 1.51 | 2.08 | 216 | 1784 |
| booking | 10 | 735.62 | 11.46 | 37.68 | 216 | 1784 |
| booking | 50 | 783.57 | 59.28 | 89.97 | 216 | 1784 |
| booking | 100 | 767.25 | 121.69 | 164.22 | 216 | 1784 |
| booking | 500 | 765.50 | 558.05 | 667.40 | 216 | 1784 |
| hot | 1 | 714.24 | 1.40 | 2.03 | 1 | 1999 |
| hot | 10 | 839.64 | 10.39 | 37.26 | 1 | 1999 |
| hot | 50 | 870.72 | 53.33 | 82.97 | 1 | 1999 |
| hot | 100 | 879.49 | 103.35 | 137.25 | 1 | 1999 |
| hot | 500 | 845.10 | 492.70 | 617.74 | 1 | 1999 |

## Interpretation

Moving from 10 to 500 clients increased booking p95 from 37.68 ms to 667.40 ms while throughput changed from 736 to 765 requests/s. The worker pool can serve several clients concurrently, but booking transactions share a single SQLite writer. The client timings combine scheduling, queueing, SQL work and socket overhead. They do not isolate the contribution of each.

The trials are short. At 500 clients each thread makes four requests. Waitlisting dominates after the first seats fill. These results do not predict sustained booking capacity on disk-backed storage or remote networks.

[Historical CSVs](../benchmarks/historical/README.md) belong to the previous implementation and are excluded from all figures above.
