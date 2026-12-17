# Server architecture

The [server entry point](../apps/server_main.cpp) parses configuration, initializes the SQLite schema and optionally loads the [seed data](../database/seed.sql). CMake embeds both SQL files. The listener prints `READY <port>` only after binding and creating the worker pool.

| Component | Responsibility |
|---|---|
| [Listener](../src/network/server.cpp) | Admit connections, enforce the connection limit and coordinate shutdown |
| [Pool](../src/concurrency/pool.cpp) | Queue one task per socket and execute it on a fixed worker |
| [Socket](../src/network/socket.cpp) | Own the file descriptor, poll for readiness and transfer framed bytes |
| [Dispatcher](../src/services/dispatcher.cpp) | Validate the [request](protocol.md), check permissions and return structured replies |
| [Catalog](../src/services/catalog.cpp) | Look up schedules and inventory, create stations, trains and dated runs |
| [Engine](../src/booking/engine.cpp) | Resolve intervals, assign seats and promote waiting parties |
| [Storage](../src/storage/database.cpp) | Manage connections, prepared statements and transactions |

## Configuration

Pass `--config FILE` to override [config/server.json](../config/server.json). Paths are relative to the process working directory unless absolute. All fields are required.

| Field | Default | Meaning |
|---|---|---|
| bind, port | 127.0.0.1, 7575 | IPv4 or localhost. Port 0 requests an ephemeral port |
| database | railsync.db | Persistent SQLite file with WAL support |
| workers | 8 | 1–256 threads |
| queue | 128 | 1–8192 pending tasks, also the requested TCP backlog |
| max_connections | 136 | 1–10000 accepted active and queued connections |
| read_ms, write_ms | 15000, 5000 | 1–600000 ms per complete frame |
| busy_ms | 5000 | 0–600000 ms SQLite lock timeout |
| session_seconds | 3600 | 1–2592000 seconds from login |

A connection occupies one worker until EOF, a socket failure, timeout or shutdown. The [concurrency notes](concurrency.md) specify admission and shutdown behavior. Server diagnostics on stderr omit payloads, session tokens and passenger details.

## Access control

[Authentication](../src/security/auth.cpp) uses libsodium Argon2id with interactive cost limits. Session tokens contain 32 random bytes. SQLite stores the token digest and expiration time. Login clears expired rows. Logout checks validity and deletes the token in one statement. A session revoked during a request does not interrupt work that was already authorized.

Public registration always creates a passenger. To provision an administrator locally, supply a password on standard input. Use the same configuration as the server. With the README setup, run this in the original shell after stopping the server, where `$run` still points to its directory. The command exits after creating the account.

```bash
read -rsp 'Admin password (10+ bytes) ' pw && echo
printf '%s\n' "$pw" | ./build/release/railsync_server --config "$run/server.json" --admin manager
unset pw
```

Only administrators can submit catalog changes through the scripted client. All ticket queries and cancellations require ownership, including those from administrators. Use loopback and synthetic credentials. The transport has no TLS or per-user rate limiting.
