# Learning RailSync by tracing a ticket

Start with the [five-minute exercise](../README.md#five-minute-exercise). Keep the first three PNRs and compare their status after each cancellation. The following modules build from a single interval to an entire loaded server. Use `bash scripts/run_tests.sh release` once. Then run individual tests with `build/release/railsync_tests --gtest_filter='Store.*'`.

## 1. Values, routes and costs

Read `include/railsync/common/common.hpp`, `include/railsync/booking/engine.hpp` and `database/seed.sql`. `Id` matches the signed width of SQLite integer identifiers. `Trip` is a plain value with a journey, a class and two indices. A JSON station code becomes an index only after the train is known. Find `resolve` and trace HWH to DGR on journey 1. Its indices are 0 and 2, so the passenger needs elementary legs 0 and 1. DGR to DHN starts at 2. The seat is available there.

Trace the four nested loops in `EveryIntervalAgainstReference`. There are ten forward intervals on five stops. Each is checked against all ten possible requests. Try replacing one strict inequality in `free_sql` with an inclusive one and predict which boundaries fail before running the test. Restore the original predicate.

A fixed 64-bit mask would need multiple words for the 130-leg test. The database instead stores sparse occupied coordinates in a B-tree. See [the cost table](database.md#costs). The critical distinction is between finding P seats that each cover L legs and finding P arbitrary seats on each of L legs.

## 2. RAII and storage ownership

Read `include/railsync/storage/database.hpp` and `src/storage/database.cpp`. SQLite is a C API. The open and prepare functions write raw handles through output parameters. Each handle is immediately adopted by a `unique_ptr` with the corresponding SQLite cleanup function. Destruction order matters. Statements are local to queries and are normally destroyed before the connection. A statement borrows its connection. A transaction references it without owning it.

Follow `Database::query`. A variadic fold binds arguments to numbered slots. `SQLITE_TRANSIENT` requests copies so temporary string data may die after binding. `Statement::next` separates rows, completion and errors. `run` expects no returned rows. Reusing an insert uses reset and clear-bindings before binding new values. `Transaction` begins during construction and rolls back during unwinding unless commit succeeded. A failed BEGIN never constructs a live guard.

Exercise `RollbackOnException`. Look for the successfully inserted first row after the second insert fails. Then compare `BusyWriterReturnsStructuredError` where a second connection cannot begin a write.

## 3. Creating a timetable

Read `src/common/common.cpp` and `src/services/catalog.cpp`. Validation rejects out-of-range integers, malformed codes, bad dates and unordered stops. `std::chrono::year_month_day::ok` handles calendar boundaries. A set catches repeated stations. A map checks a common fare per class while creating coaches and seats. A complete route replacement is one transaction. Insert a duplicate terminal in the second version and observe why the old timetable survives.

Search joins two aliases of stops, requiring the source index to precede the destination. A deferred transaction keeps all availability calculations in the same snapshot. A search result can be stale by booking time. The booking transaction repeats the necessary checks.

## 4. From a successful request to a PNR

Read `src/security/auth.cpp`, `src/services/dispatcher.cpp` and `src/booking/engine.cpp`. Login verifies a salted hash. A bearer token indexes the stored session by digest. Authentication yields a small `User` value. Ownership filtering is part of SQL for status and cancellation.

Follow these calls with the payload in [the protocol guide](protocol.md).

1. `Dispatcher::handle` parses the envelope and extracts the ID, operation and session. `dispatch` authenticates and passes the user ID to `book`.
2. `book` copies validated passenger names into a vector. Its transaction acquires the writer slot, resolves the interval and checks permanent capacity.
3. A random PNR identifies a new WAITLISTED booking. Passenger inserts yield IDs in input order. The provisional state is invisible to other connections.
4. `confirm` calls `free_seats` with a limit equal to group size. A short result leaves the group waiting with zero allocations. Otherwise the guarded state update changes one booking. Nested loops insert each passenger's legs.
5. `details` reads the first leg for the assigned seat and computes the whole party's fare. A waiting party gets a position. Commit happens before the success result reaches the network.
6. Compare the response to the seat rows. For two passengers over four legs, expect eight allocations. Use `NoPartialAllocationWhenOneFree` to study the insufficient-capacity branch.

## 5. Cancellation, ordering and promotion

Trace `cancel → promote → confirm` with one passenger on HWH–DGR and another on DGR–DHN. A BWN–ASN request waits. Removing the first ticket releases legs 0 and 1. Leg 2 still conflicts. Removing the second ticket releases legs 2 and 3, making the entire requested interval available.

The waiting list is a partial index over ordinary bookings. Booking ID supplies stable FIFO order. `promote` first captures candidates, then changes statuses. A failed-size map is local to that pass. Explain why it is safe to skip another group of three after a group of two failed on the same interval. Explain why using the same map across cancellations would be wrong. Check `FailedFitDoesNotBlockSmallerOrDifferentIntervals`.

## 6. Bytes, file descriptors and the OS

Read `src/network/socket.cpp`, `src/protocol/protocol.cpp`, `apps/client_main.cpp` and `apps/server_main.cpp`. A file descriptor is a process-local index into kernel resources. `Socket` is movable and noncopyable. Moving exchanges the old descriptor with -1, so only one destructor closes it. `std::optional` represents clean EOF or a temporarily unavailable accept result. An incomplete payload instead raises an error.

Trace `call → send_frame → receive_frame`. TCP delivers a byte stream. A network-order length delimits each JSON object. Nonblocking connect completion needs `SO_ERROR`. A readiness notification does not guarantee a full transfer. Absolute monotonic deadlines survive interrupts and fragmented reads. `MSG_NOSIGNAL` turns a closed-peer write into an error instead of terminating the process. Reproduce fragmentation in `tests/integration/tcp.py` and short writes in `Protocol.ShortWritesAndCoalescing`.

## 7. Workers and competing writers

Read `src/concurrency/pool.cpp`, `src/network/server.cpp` and `tests/concurrency/reservations.cpp`. The queue mutex protects both the queue and stopping flag. The condition variable atomically releases that mutex while waiting. A predicate handles spurious wakeups. A packaged task moves its callable into the queue and records exceptions for its future. The service captures a shared socket because the listener must retain ownership for a possible rejection. The worker has a thread-local database. The registry lock protects descriptor membership through shutdown.

Run `Store.HundredForLastSeat`. A barrier releases 100 tasks. A and B both want the last seat. A wins BEGIN IMMEDIATE. B waits without holding an application mutex. A writes and commits. B sees the committed segments and joins the waiting list. The database primary key would reject an overlapping insert even if the selection query were wrong. `Store.OverlapAndDatabaseGuard` deliberately attempts that insert inside a transaction that rolls back.

Compare the direct test with `last_seat` in the Python harness. The former contends with independent database connections. The latter also exercises admission, a finite worker pool, TCP framing and authentication. [Lock ordering and shutdown](concurrency.md) explain the safety argument. Sanitizers can detect some execution mistakes. They cannot prove correct seat assignment, which is why tests inspect committed rows.

## 8. Performance experiments

Read `apps/bench_main.cpp` and `scripts/matrix.py` last. Latches release pre-created clients together. Each owns a PRNG, pending ticket and latency vector. Joining all jthreads makes the vectors safe to merge without per-sample locks. Sorting n observations costs O(n log n) time and O(n) sample storage. Nearest-rank p99 is the observation at one-based rank ceil(0.99n).

Start with the [benchmark report](benchmarking.md). Compare p95 with mean latency. Inspect confirmed bookings per second alongside total throughput. A fast waitlist insertion consumes no seat. Check how the 500-client run distributes only two attempts per client. Repeat with a longer duration to separate startup from steady state.

## Further exercises

- Add a regression case where each leg has a free seat but no single seat spans both legs.
- Add a read-only timetable display that renders minute offsets as day and clock time.
- Compare eligible FIFO with strict FIFO using the same cancellation trace and measure blocked small parties.
- Add a histogram of time spent acquiring the writer slot. Keep labels free of passenger and session data.
- Profile promotion over many distinct intervals and compare a temporary bitmap with indexed SQL while preserving the database uniqueness check.
