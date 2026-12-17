# Scope and trust boundary

RailSync is a local Linux teaching system. Synthetic times, fares, dates, passengers and services have no operational meaning. The origin date identifies a run, even for boarding after midnight. The system does not check whether departure has passed. Each train runs at most once per date. Editing a published route requires a new train code. Price and capacity are set when creating a journey. Reservations cover whole parties and do not guarantee adjacent seats.

## Security assumptions

- Keep TCP on loopback and use disposable credentials. The transport exposes passwords, sessions and passenger data to anyone who can observe it. Public use would require authenticated TLS, managed secrets, abuse controls, a deployment review and additional hardening.
- Password verification uses libsodium Argon2id interactive limits. Login cost can reveal whether a username exists. Concurrent hashing consumes significant memory. There is no per-user rate limit. The server requests a restrictive file creation mask. Protect existing files and avoid cloud-synced live data.
- A session is a random 32-byte bearer secret. The database stores a BLAKE2b digest via libsodium and an absolute expiration. Expired rows are ignored immediately and purged on login. Multiple sessions may coexist. Revocation does not interrupt already authenticated work. Session environment variables and scripted login output must be kept private.
- Request IDs and operation names are diagnostic fields. Do not embed sensitive values. The local admin bootstrap assumes trusted filesystem and shell access. Use a non-echoing password prompt as in the README.

## Engineering limits

Linux signalfd, accept4, poll and POSIX TCP are used with IPv4. The demo uses one service and one WAL file. SQLite permits one writer at a time, even across independent journeys. A long promotion transaction can delay unrelated writes. Searches page by offset and history uses a descending cursor. The terminal search shows the first page. Scripted clients can request further pages. The load generator uses one shared account, one thread per client and stores latency samples in memory. Bound long runs and choose a session lifetime that covers them.

A network timeout can leave the client uncertain about a committed write. Check booking history. V1 provides ordinary SQLite transactions, rollback and normal restart persistence. Exercises for a later version include ticket changes, alternative fairness policies, authenticated transport, event-driven connection handling and safe retry semantics. Keep those experiments separate from the V1 measurements.
