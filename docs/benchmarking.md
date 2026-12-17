# TCP benchmark report

On this WSL2 host the highest observed throughput was **2,098.69 completed requests/s** with eight workers, 50 clients and a 95% search target. The same worker count at 500 mixed clients completed 1,220.23 requests/s with a p95 of 401.71 ms. These are short local measurements.

[Request results](../benchmarks/results/wsl2/tcp.csv) · [Server resources](../benchmarks/results/wsl2/server.csv) · [Promotion comparison](../benchmarks/results/wsl2/promotion.csv)

## Setup and reproducibility

- Measured 2026-12-17 on Intel Core i5-13420H, 12 logical CPUs visible, 6.6 GiB WSL memory and Ubuntu 26.04 x86-64, Linux 6.6.114.1-microsoft-standard-WSL2.
- GCC 15.2 release build, CMake 4.2.3, SQLite runtime 3.46.1 in WAL mode, libsodium 1.0.18 and nlohmann/json 3.11.3. Client and server shared the host. TCP loopback, ephemeral ports, Linux temporary files under /tmp on tmpfs.
- Each of 120 combinations used a fresh server and newly seeded database. Each ran 1,000 attempted operations with seed 42. Queue 1,024, connection cap 1,100, busy timeout 15 s, ERROR logging. No retries. The server received SIGTERM after each run. The harness checked integrity, foreign keys and passenger coverage afterward. Every hot run also checked for exactly one confirmed booking.
- Each virtual client has a thread, seeded Mersenne Twister, private samples and at most one outstanding operation. Threads start together and divide request indices round-robin. Each operation uses a new TCP connection with one shared benchmark account. Account setup is outside request timing. Request sequences are repeatable for fixed client count, but scheduling affects outcomes and seed streams change as clients change.

```bash
bash scripts/build.sh release
bash scripts/run_benchmarks.sh build/release benchmarks/results/my-run
# Select a subset with environment variables
CLIENTS="10 50" WORKERS="4 8" REQUESTS=2000 WORKLOADS="hot mixed" \
  bash scripts/run_benchmarks.sh build/release
```

For a single custom experiment, start a disposable server with `--seed`. The benchmark creates an account and bookings on that server. Avoid pointing it at a database you want to preserve.

```bash
./build/release/railsync_bench --host 127.0.0.1 --port 7575 --clients 25 \
  --requests 10000 --seconds 15 --workload mixed --search-pct 60 \
  --contention 70 --seed 42 --workers 8 --csv sample.csv
```

`--workers` labels the CSV and must match the running server. The matrix actually changes the server configuration. With both stopping criteria, clients stop issuing requests at the first limit and finish any in flight. With seconds alone the internal request ceiling is one billion. The benchmark exits 2 if operations failed and 1 on setup or reporting failure.

| Workload | Default behavior |
|---|---|
| search | 95% searches for HWH to DHN on 2030-01-15, remainder bookings |
| booking | 10% searches and 90% bookings |
| mixed | 50% search target |
| hot | Every client requests the single CC seat on journey 1 |
| churn | Each client alternates booking and cancelling its own last PNR, including waiting tickets |

Ordinary bookings choose journeys 2 and 3 with 216 combined SL seats. `--contention` is the percentage of bookings directed to the one-seat run. Hot forces 100%. `--search-pct` overrides the base search probability when a cancellation is not pending. Percentages describe sampling probabilities.

## Results

All **120,000** operations completed, including 37,428 searches, 22,405 initially confirmed bookings, 48,167 waiting bookings and 12,000 cancellations. Zero recorded errors or BUSY replies. Waiting is a successful application outcome. Promotions after the initial reply are outside confirmed throughput. Error percentage uses attempts as denominator. Latency includes connect, request serialization and exchange, queuing and reply parsing. Percentiles use nearest rank across attempts. RPS divides completed operations by elapsed time from thread release through joins.

### Throughput by pool size with 50 clients

| Workers | Search RPS | Booking RPS | Mixed RPS | Hot RPS | Churn RPS |
|---:|---:|---:|---:|---:|---:|
| 4 | 1648.0 | 806.1 | 1318.8 | 914.0 | 1069.0 |
| 8 | 2098.7 | 758.1 | 1145.9 | 896.5 | 997.7 |
| 16 | 1861.7 | 822.4 | 1304.8 | 937.0 | 926.2 |
| 32 | 2030.4 | 759.7 | 1197.2 | 774.2 | 980.4 |

### Outcomes and latency with eight workers and 50 clients

| Workload | Confirmed | Waiting | Cancelled | Confirmed/s | Mean ms | p50 ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| search | 44 | 0 | 0 | 92.34 | 23.11 | 22.93 | 27.19 | 31.67 | 34.81 |
| booking | 216 | 686 | 0 | 163.75 | 57.77 | 53.05 | 93.51 | 192.48 | 804.07 |
| mixed | 216 | 275 | 0 | 247.52 | 37.71 | 36.62 | 51.03 | 139.97 | 366.93 |
| hot | 1 | 999 | 0 | 0.90 | 47.67 | 44.18 | 75.19 | 149.23 | 770.04 |
| churn | 500 | 0 | 500 | 498.87 | 42.27 | 40.29 | 62.63 | 151.19 | 579.60 |

### Mixed workload with eight workers

| Clients | RPS | Mean ms | p50 ms | p95 ms | p99 ms | Max ms | CPU % | Peak KiB |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 580.61 | 1.71 | 1.64 | 2.47 | 3.24 | 4.07 | 87.68 | 72532 |
| 10 | 1307.66 | 6.57 | 2.98 | 20.41 | 83.17 | 433.30 | 162.29 | 72660 |
| 25 | 1141.04 | 16.36 | 13.53 | 24.23 | 116.88 | 743.71 | 148.28 | 72660 |
| 50 | 1145.93 | 37.71 | 36.62 | 51.03 | 139.97 | 366.93 | 170.3 | 72276 |
| 100 | 1134.66 | 73.46 | 70.09 | 114.84 | 183.93 | 440.61 | 160.35 | 72276 |
| 500 | 1220.23 | 298.96 | 354.86 | 401.71 | 433.45 | 743.25 | 160.9 | 72404 |

CPU uses process user and system ticks from /proc divided by wall time, with 100% equal to one logical CPU. Peak memory uses Linux VmHWM. Both include account setup and password hashing. CPU samples are coarse on short runs. Across the matrix CPU ranged from 83.85% to 566.76% and the highest peak resident set was 72,828 KiB.

## What limited throughput

At 50 clients, four workers delivered 914 hot operations/s and 32 delivered 774. Hot p95 rose from 70.95 to 141.79 ms. The writer slot serializes allocation, waiting-index updates and commits. Extra workers can spend time waiting for it. Zero busy responses means waits stayed within the configured timeout. It says little about the time lost to contention. Search work benefited from concurrent readers up to eight workers in this slice.

Mixed throughput with eight workers was similar at 10 and 500 clients while p95 grew from 20.41 to 401.71 ms. The finite workers, connection setup and scheduling all contribute to latency. No component-level profiler was used to isolate their shares.

### Measured promotion change

A pilot showed a long tail when 500 clients alternated booking and cancellation. The initial implementation repeated SQL seat probes for every waiting party. The revised pass remembers the smallest failed party size per exact interval. Eligibility only decreases as that pass consumes inventory. The regression test checks that smaller parties and different intervals remain eligible.

Three additional pairs used eight workers, 500 clients, 1,000 churn operations and seed 42. Each pair ran the first release build followed by the revised build on a fresh database. Median throughput across the three runs rose from **386.59 to 881.41 requests/s**. Median run p95 fell from **1,799.02 to 656.60 ms**. These 6,000 operations are separate from the matrix. The two builds also differ in input validation details. Arrival order, available supply and number of actual promotions vary between runs. The comparison supports the change on this workload without establishing a general speedup.

## Limits of the experiment

The matrix has one short trial per cell. With 500 clients there are just two operations per thread. Some runs exhaust inventory quickly, changing the work per request. These figures reflect a closed-loop load on shared WSL resources and memory-backed storage. They cannot predict durable disk costs, wide-area delays or sustained production capacity. Extend trials, repeat in randomized order, use a dedicated disk-backed test directory via TMPDIR and collect writer-wait timings before choosing a deployment configuration.
