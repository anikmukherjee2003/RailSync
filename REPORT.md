# RailSync V1.0 implementation report

**Verified on Ubuntu 26.04 under WSL2, 17 December 2026.** The Linux server, client and load generator built successfully. All 18 Google Tests and the end-to-end integration suite passed in release, ASan/UBSan and TSan configurations. Both the direct and the network 100-way races produced exactly one confirmed passenger on the last seat. No unresolved critical correctness defect was observed in the exercised paths.

## Deliverables and architecture

The listener admits TCP connections to a bounded queue. A fixed C++ thread pool handles framed JSON, authenticates requests and calls the catalog or reservation engine. Each worker has a private SQLite connection. WAL supports reader snapshots. BEGIN IMMEDIATE serializes competing writers before seat selection. The allocation primary key prevents a second holder on any occupied leg. Cancellation, release and eligible FIFO promotion commit together.

| Area | Implemented | Verification |
|---|---|---|
| Accounts | Argon2id, random sessions with digest lookup, expiry, logout, roles, admin bootstrap | Registration, duplicates, wrong password, expired session, logout, permission and ownership failures |
| Catalog | Train creation and rename, station creation, stop order and times, dated runs, coaches, fares and capacity | Admin TCP workflow, invalid route rollback, search, class filter, timetable after restart |
| Inventory | Deterministic half-open intervals, dated seats and full-party assignment | All 100 pairs of intervals on five stops, long route through 130 legs, adjacent reuse, overlap and bypassed allocator constraint |
| Ticketing | Unique PNRs, waiting position, history pagination, whole-party cancellation and automatic promotion | No partial allocation, cancelled and promoted states, 102 distinct PNRs across three pages, persistence |
| Concurrency | Fixed pool, bounded queue, connection limit, database serialization, RAII ownership | Full queue, exception propagation, competing cancellations, concurrent promotion, 160 booking/cancel cycles, busy writer |
| Protocol | IPv4 POSIX sockets, framed JSON, deadlines, error responses, sequential requests and signal shutdown | Fragmentation, small send buffer, coalescing, malformed input, oversize, partial disconnect, idle timeout, admission cap and SIGTERM |
| Operations | Interactive and scripted client, admin menu, metrics, severity-filtered logging | Menu exercised with redirected input, scripted workflow, counters and observed log output |
| Performance | Real TCP load generator, timed or request-limited mode, percentiles, resource sampler and CSV | Timed smoke test, 120-run matrix, six additional comparison runs, SQL checks after stress |

The interactive tests use piped input. Terminal echo handling, every possible kernel interrupt, long-running load and production security were outside the automated checks. No warning suppression or test exclusion was used. One integration check initially signalled shutdown immediately after TCP connect. It now completes a round trip first to distinguish a worker-owned idle connection from a socket waiting in the kernel backlog.

## Repository map and line counts

```text
RailSync/
├── CMakeLists.txt, CMakePresets.json, .clang-format, .gitattributes, .gitignore
├── README.md, PROGRESS.md, REPORT.md, LICENSE
├── apps/                  server_main.cpp, client_main.cpp, bench_main.cpp
├── include/railsync/      public headers mirroring src/
├── src/                   booking, common, concurrency, network, protocol,
│                          security, services, storage
├── config/                server.json
├── database/              schema.sql, seed.sql, sql.hpp.in
├── tests/                 fixture.hpp, unit, concurrency, integration
├── scripts/               setup, build, test, benchmark drivers and matrix.py
├── benchmarks/results/wsl2/  tcp.csv, server.csv, promotion.csv
└── docs/                  eight guides with seven Mermaid diagrams
```

Physical lines counted with `wc -l`, including comments and blank lines, excluding generated files and third-party dependencies.

| Scope | Lines |
|---|---:|
| C++ applications, library and headers under apps, src, include | 1,714 |
| Google Test C++ under tests | 361 |
| Python and Bash integration code | 221 |
| All test code | 582 |
| All handwritten C++ including tests | 2,075 |

The implementation is shorter than the suggested range. It uses shared SQL queries and a small Trip value type without separate classes for every database row. C++ owns the service, clients, worker pool and benchmark. Python standard-library scripts manage subprocesses, packet-level tests, temporary datasets and Linux resource sampling. The repository includes an MIT license as a project default.

## Run and reproduce

In this workspace, the already tested Linux executables are in `build/`. Set `bin=build` in WSL and follow [the private demo setup](README.md#run-locally) to create the first administrator and start the server. No user password or live demo database was left in the checkout.

```bash
# Rebuild on an Ubuntu installation with the development packages
bash scripts/setup.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/railsync_server --seed
# In a second WSL terminal from the repository root
./build/railsync_client
```

Use the private config from the README for ongoing use on a synced checkout. The no-config example writes to the current directory. `bash scripts/run_tests.sh asan` and `bash scripts/run_tests.sh tsan` create independent builds. `bash scripts/run_benchmarks.sh build` runs the matrix on fresh servers. See [the benchmark guide](docs/benchmarking.md) for a single benchmark command.

On this machine, the installed runtime libraries were used with Ubuntu development files extracted into a private temporary WSL directory because sudo required interactive authentication. No system packages were changed. [The journal](PROGRESS.md) records the build path. The binaries were copied to the workspace and verified again there. Rebuilds after temporary files expire should use the standard dependency setup.

## Final verification

| Build | Google Test suite | TCP integration | CTest elapsed |
|---|---|---|---:|
| GCC 15.2 Release | 18 passed | Passed | 8.14 s |
| Debug with AddressSanitizer and UndefinedBehaviorSanitizer | 18 passed | Passed | 11.65 s |
| Debug with ThreadSanitizer | 18 passed | Passed | 10.49 s |

Each build has two CTest entries. No sanitizer findings were reported. The checks combine concurrent service calls, real clients, SQL inspection and normal shutdown/restart. Instrumentation covers project code. System libraries were supplied as distribution binaries.

## Performance and trade-offs

The [measured matrix](benchmarks/results/wsl2/tcp.csv) covers 1, 10, 25, 50, 100 and 500 clients, 4, 8, 16 and 32 workers, five workload distributions and 1,000 operations per cell. **120,000 operations completed with zero recorded errors**. Of those, 22,405 bookings confirmed immediately and 48,167 joined waiting lists. A fast waiting reply does not imply a seat was sold.

Peak observed search-heavy throughput was 2,098.69 requests/s with 50 clients and eight workers. At 500 mixed clients and eight workers, throughput was 1,220.23 requests/s with 401.71 ms p95. SQLite's single writer, the finite worker queue and repeated promotion queries limit scaling. Avoiding repeated impossible fits raised median throughput from 386.59 to 881.41 requests/s in three pairs of 500-client churn trials. These short loopback tests used memory-backed temporary storage. See [full results and limitations](docs/benchmarking.md).

The server trusts the local environment and uses cleartext TCP. Keep it on loopback. Earlier groups that cannot fit may be bypassed and can starve. One active connection occupies a worker. Timetables freeze once a run is published. A lost reply requires checking history before resubmission. See [limitations](docs/limitations.md).

## Learning order and extensions

Read [the learning guide](docs/learning_guide.md) in order from intervals and SQL ownership to authentication, booking, cancellation, TCP, synchronization and benchmarking. Trace the three-ticket example before studying the two-writer sequence. Then use [60 interview questions](docs/interview_questions.md) for review.

Useful extensions include a strict-FIFO comparison, per-operation writer-wait histograms, event-driven idle connection handling, TLS and longer disk-backed measurement trials.

## Resume bullets

- Built a C++20 railway reservation server using POSIX TCP, a bounded worker pool and SQLite WAL with transactional segment-level seat allocation.
- Verified one confirmation in a 100-client last-seat race and tested concurrent cancellation, group booking and automatic promotion under ASan, UBSan and TSan.
- Benchmarked 120,000 loopback requests across five workloads and up to 500 clients, measuring a peak of 2,099 requests/s on a search-heavy workload.
