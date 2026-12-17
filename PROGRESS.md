# RailSync V1.0 build journal

## Environment and design

Started from an empty Git repository on Windows. Target Ubuntu 26.04 on WSL2, GCC 15.2, 12 logical CPUs and 6.6 GiB RAM. Use Linux storage for test databases. Inspecting development packages.

Design decisions
- Separate C++ client, benchmark and server linked with a common library.
- Each worker uses its own SQLite connection. BEGIN IMMEDIATE encloses allocation, cancellation and FIFO promotion. Unique elementary segment keys arbitrate conflicts.
- Immutable route after first journey. Each dated run owns its own seat inventory. Use half-open intervals, deterministic seat order and whole-party waitlisting.
- Bound both connection queue and socket I/O. Never replay a request on reconnect.

Pending implementation, builds, tests, sanitizer checks, measurements and documentation. No verification yet.

## First build

Implemented storage, schema, seed, auth, catalog, allocation, promotion, metrics, pool, framed TCP, CLI, and workload generator. Build in progress. SQLite and sodium runtimes are installed, missing development packages and clang-format extracted privately in WSL under /var/tmp/railsync.HfpZ2c/deps. For this environment set CMAKE_PREFIX_PATH to its usr directory and pass -DSQLite3_LIBRARY=/usr/lib/x86_64-linux-gnu/libsqlite3.so.0 -DSODIUM=/usr/lib/x86_64-linux-gnu/libsodium.so.23. Standard installations can use scripts/setup.sh.

Next add unit and concurrency suites, TCP integration and benchmark isolation, then verify and document. No confirmed results yet.

## First verification

All 16 initial Google Tests passed, as did the TCP integration run and the first ASan/UBSan build. Both the direct SQLite and TCP 100-way races yielded 1 confirmed, 99 waiting. The preliminary 500-client churn run took 3.30 s for 1,000 attempts under concurrent compilation. Avoid repeated failed seat probes for equal intervals and no smaller group within one promotion pass. A new test covers smaller parties and disjoint intervals. Added busy handling, connection cap and timed benchmark checks.

Pending clean release and sanitizer reruns, full measurement matrix and final documentation. WSL binaries and build logs are under the temporary build root described above.

## Completed verification and handoff

- Resolved GCC's temporary key warning by using a literal key parameter for the array accessor. Rebuilt all three configurations. The direct and TCP 100-way races and promotion tests passed.
- Fixed a shutdown-test race by exchanging a frame before signalling an idle connection. Added interactive menu, filtered search and three-page history checks. Final CTest runs passed both targets in release (8.14 s), ASan/UBSan (11.65 s) and TSan (10.49 s). Each included 18 Google Tests and TCP integration. No sanitizer reports.
- Measured 120 combinations and 120,000 requests without a recorded operation failure. Verified database integrity and allocation coverage after runs. In three additional paired trials the revised promotion code raised median churn throughput from 386.59 to 881.41 requests/s.
- Verified the copied Linux executables in build/ by running the Google Tests and external TCP integration harness again. All passed. The source builds remain under /var/tmp/railsync.HfpZ2c/{release,asan,tsan} until temporary storage is cleared.
- README.md covers startup and clean demo data. REPORT.md contains the acceptance audit, metrics and remaining limits. The eight guides include 60 interview questions and seven diagrams.

No pending V1 implementation tasks or known critical defects. Keep this local-only system on loopback. Benchmark runs are short and memory-backed. A long waiting queue can hold the SQLite writer and an earlier large party can starve under eligible FIFO.
