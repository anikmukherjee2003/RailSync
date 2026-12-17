# Architecture and operations

```mermaid
flowchart TD
    CLI[Terminal or script] -->|TCP| L[Linux listener]
    B[railsync_bench] -->|TCP| L
    L --> Q[Bounded task queue]
    Q --> W[Fixed worker pool]
    W --> F[Frame reader and JSON parser]
    F --> D[Dispatcher]
    D --> A[Authentication and permissions]
    A --> C[Catalog]
    A --> R[Reservation engine]
    R --> P[Promotion]
    A --> M[Atomic metrics]
    C --> S[Worker SQLite connection]
    P --> S
    R --> S
    A --> S
    S --> DB[(SQLite WAL)]
```

The server initializes the schema before announcing readiness. Linux `poll` watches a nonblocking listen socket and a `signalfd`. A connection becomes one packaged task. Its worker handles successive frames serially. An idle CLI holds no socket between menu choices. For scripted clients see [the wire contract](protocol.md).

The common library links all three executables. The network layer knows file descriptors, deadlines and bytes. The protocol layer builds envelopes. The dispatcher validates inputs, checks roles and measures request time. Catalog and booking functions consume validated fields and return JSON values. `Trip` carries the resolved journey, class and stop indices between queries. SQL strings are fixed and runtime values are bound. CMake embeds the schema and demo SQL, so server startup only needs the config and writable database directory.

```mermaid
sequenceDiagram
    participant C as Client
    participant W as Worker
    participant D as Dispatcher
    participant E as Booking engine
    participant S as SQLite
    C->>W: Length and book_ticket JSON
    W->>D: Validated frame bytes
    D->>S: Check session digest and expiry
    D->>E: User ID and payload
    E->>S: BEGIN IMMEDIATE
    E->>S: Resolve interval and insert waiting party
    E->>S: Probe free seats in coach and number order
    alt Entire party fits
        E->>S: Confirm and insert all segments
    else No complete fit
        E->>S: Read queue position
    end
    E->>S: Read details and COMMIT
    E-->>D: PNR and passenger details
    D-->>W: Response and updated counters
    W-->>C: Length and JSON
```

## Configuration

All keys in `config/server.json` are required. A path is relative to the process working directory unless absolute.

| Field | Default | Meaning |
|---|---|---|
| bind, port | 127.0.0.1, 7575 | Numeric IPv4 or localhost. Port 0 requests an ephemeral port |
| database | railsync.db | Persistent file with WAL support |
| workers | 8 | 1–256 threads |
| queue | 128 | 1–8192 tasks, also requested kernel backlog |
| max_connections | 136 | 1–10000 accepted active and pending connections |
| read_ms, write_ms | 15000, 5000 | 1–600000 ms for each full frame |
| busy_ms | 5000 | 0–600000 ms SQLite busy timeout |
| session_seconds | 3600 | 1–2592000 seconds from login |
| log_level | INFO | DEBUG, INFO, WARN or ERROR |

The effective accepted capacity is bounded by both max_connections and workers plus queue. The kernel also limits pending connects. Size the worker count with password hashing in mind. Simultaneous Argon2id calls each consume the library's interactive memory budget.

## Observability

`metrics` returns process-local counts. Successful and unsuccessful requests include frames passed to the dispatcher. Incomplete frames, rejected connections and socket failures are outside that count. Average microseconds spans parsing through dispatch and excludes queue time, socket transfer and response serialization. Confirmed and waitlisted count initial booking outcomes. Later promotions change stored status. A successful cancellation of either state increments cancellations. Busy counts surfaced database lock errors. Values are sampled independently and the metrics request itself finishes after its snapshot.

One synchronized stderr line per logged request includes UTC time, severity, thread, request ID, operation, elapsed microseconds and a safe error code. DEBUG adds connection diagnostics. The logger omits bodies, responses and session fields. Use opaque correlation IDs. See [concurrency](concurrency.md) for shutdown behavior.
