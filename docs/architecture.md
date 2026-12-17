# Architecture and configuration

```mermaid
flowchart LR
    C[CLI or benchmark] -->|TCP| L[Listener]
    L --> Q[Bounded queue]
    Q --> W[Worker pool]
    W --> D[Request dispatcher]
    D --> A[Authentication]
    A --> T[Train catalog]
    A --> R[Reservations]
    T --> S[(SQLite WAL)]
    R --> S
```

## Reservation rules

- A seat covers the interval `[source, destination)`. The [schema](../database/schema.sql) enforces uniqueness on `(journey, seat, segment)`.
- The [reservation engine](../src/booking/engine.cpp) uses `BEGIN IMMEDIATE` before seat selection. A party receives seats for every requested segment or waits as a group. Parties larger than the class capacity are rejected.
- Cancellation releases seats and promotes eligible parties in one transaction. An earlier party that cannot fit keeps its position while smaller parties may advance. Large groups can wait indefinitely.
- Each worker owns a SQLite connection. WAL permits concurrent readers, while writes serialize across journeys.

## Server configuration

Pass `--config FILE` to override [config/server.json](../config/server.json). All fields are required. Relative database paths resolve from the server's working directory.

| Field | Default | Range or behavior |
|---|---|---|
| `bind`, `port` | 127.0.0.1, 7575 | IPv4 or localhost. Port 0 selects an ephemeral port |
| `database` | railsync.db | Writable SQLite file with WAL support |
| `workers` | 8 | 1–256 threads |
| `queue` | 128 | 1–8192 pending connections |
| `max_connections` | 136 | 1–10000 active and queued connections |
| `read_ms`, `write_ms` | 15000, 5000 | 1–600000 ms per frame |
| `busy_ms` | 5000 | 0–600000 ms SQLite busy timeout |
| `session_seconds` | 3600 | 1–2592000 seconds from login |
| `log_level` | INFO | DEBUG, INFO, WARN or ERROR |

## Operations

Each active connection occupies a worker. The server rejects excess connections when the queue or connection limit is reached. SIGINT and SIGTERM stop admission, interrupt idle reads and allow in-flight requests to finish. Check booking history before retrying a request after a lost reply.

Passwords use Argon2id. The database stores session token digests and expiry times. The [TCP protocol](protocol.md) has no transport encryption or per-user rate limiting. Restrict access to trusted local clients.

The admin `metrics` command reports connection counts, queue depth, request outcomes, initial booking states, cancellations, database busy responses and mean dispatch latency. Dispatch latency excludes queue time and network I/O.
