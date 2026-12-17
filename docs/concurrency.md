# Concurrency and fairness

## From accept to join

```mermaid
stateDiagram-v2
    [*] --> Running: create fixed workers
    Running --> Sleeping: no queued task
    Sleeping --> Running: submit and notify
    Running --> Running: full queue rejects new task
    Running --> Draining: close
    Sleeping --> Draining: close and notify all
    Draining --> Joined: queue empty and workers return
    Joined --> [*]
```

`Pool` owns a bounded FIFO of move-only packaged tasks. A predicate protects against spurious wakeups. Submission returns false when full or closed. The listener attempts a short OVERLOADED reply and closes the rejected peer. The application queue, connection cap and kernel backlog address different stages of admission.

A worker moves one task out and releases the queue mutex before running it. Exceptions from packaged tasks propagate via futures. The server catches handler errors locally. Construction joins partially created workers on failure. Destruction closes submission, wakes all workers and joins them. The owning thread destroys the pool.

The server blocks SIGINT and SIGTERM before creating workers. A Linux signal descriptor wakes the listener. Admission closes and the registry marks connections closing. Shutdown interrupts read sides of worker sockets and permits active replies to finish within write deadlines. Tasks waiting to start observe the flag and release their sockets. Unaccepted or unread requests can lose their connection. A request already executing SQL can still commit. No worker is detached.

## Who owns each lock

1. The listener may take the connection registry mutex and then briefly enter `Pool::submit`. A worker has already dropped the pool mutex before registering its socket. The shutdown path releases the queue lock before visiting the registry.
2. The registry mutex serializes membership and admission accounting. The captured socket outlives registration, so an interrupted descriptor cannot be recycled under the shutdown loop. No application lock is held across blocking frame I/O or SQL.
3. Each worker lazily owns one SQLite connection for the thread's lifetime. `SQLITE_OPEN_NOMUTEX` is safe here because connections and statements stay on their owning thread. Atomic metrics avoid sharing request state. Synchronized log streams emit complete lines.
4. SQLite serializes writers across all trains. A read-only multi-query operation opens a deferred snapshot. Writers acquire their reservation before checking availability. No in-memory seat lock needs to be coordinated with SQL. The busy timeout bounds SQLite lock waits where supported. A timeout returns BUSY. No automatic replay occurs.

```mermaid
sequenceDiagram
    participant A as Worker A
    participant DB as SQLite
    participant B as Worker B
    A->>DB: BEGIN IMMEDIATE
    B->>DB: BEGIN IMMEDIATE waits
    A->>DB: Last seat free, insert legs and commit
    DB-->>B: Writer acquired
    B->>DB: Probe same interval after A
    DB-->>B: No free seat
    B->>DB: Commit waiting party
```

If B wins the race, the order reverses. Request arrival time alone does not define booking order. Unique segment keys independently reject conflicting inserts. Two competing cancellations also serialize. The second writer reads CANCELLED and fails without another promotion.

## Persistent waiting policy

```mermaid
flowchart TD
    C[Cancel confirmed party] --> R[Release segments]
    R --> Q[Collect waiting parties on intersecting intervals in booking ID order]
    Q --> N{Next candidate?}
    N -->|No| T[Commit all changes]
    N -->|Yes| F{Whole party fits?}
    F -->|No| S[Keep place and record failed size for interval]
    S --> N
    F -->|Yes| P[Confirm and allocate every leg]
    P --> N
```

Position is one-based among waiting bookings for the same journey and class, regardless of interval. It is recomputed from persisted rows. Cancellation creates new supply only where the freed journey, class and interval intersect. Promotion scans that subset in increasing ID order. It skips an unsatisfied group, so a smaller party or a different interval may advance. A new booking likewise uses currently free seats. This maximizes reuse but a large party can starve.

During one promotion pass the set of free seats only shrinks. If a group of size k fails on an exact interval, groups of at least k on that interval can be skipped for the rest of that transaction. A smaller group must still be tested. The cache dies at transaction end. Candidate IDs are materialized before updating the waiting index, avoiding mutation during a scan.

Long queues extend the writer critical section. A pool of blocking workers is straightforward to debug, but every active connection occupies a worker and many contending writers spend time asleep. Absolute frame deadlines stop byte-at-a-time stalls. A continuously active client can still monopolize a worker. See [measurements](benchmarking.md).
