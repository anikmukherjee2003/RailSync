# Storage, intervals and transactions

```mermaid
erDiagram
    USERS ||--o{ SESSIONS : authenticates
    USERS ||--o{ BOOKINGS : owns
    STATIONS ||--o{ STOPS : identifies
    TRAINS ||--o{ STOPS : orders
    TRAINS ||--o{ JOURNEYS : runs
    JOURNEYS ||--|{ COACHES : contains
    COACHES ||--|{ SEATS : contains
    JOURNEYS ||--o{ BOOKINGS : serves
    BOOKINGS ||--|{ PASSENGERS : groups
    PASSENGERS ||--o{ ALLOCATIONS : holds
    SEATS ||--o{ ALLOCATIONS : occupies
```

Read [schema.sql](../database/schema.sql) alongside [engine.cpp](../src/booking/engine.cpp). A train has one ordered schedule. Stops have a unique station per train and a zero-based index. The service freezes stops after the first dated journey. Each journey has independent coaches and inventory. Capacity is the number of seat rows. Coaches in the same class must have equal per-segment fares, checked during creation. All prices are integer paise. Bookings reference stable intervals and classes. A train rename updates the display name for all dates.

## Seat model

```mermaid
flowchart LR
    A((A)) -->|0| B((B))
    B -->|1| C((C))
    C -->|2| D((D))
    D -->|3| E((E))
    subgraph Seat_1
    X["A to C owns 0,1"] --- Y["C to E owns 2,3"]
    end
    Z["B to D wants 1,2"] -. conflict .-> X
    Z -. conflict .-> Y
```

A request from index `a` to `b` reserves `[a,b)`. Intervals overlap exactly when `a < d && c < b` for another interval `[c,d)`. No machine-word mask is involved. The service accepts 2–512 stops, including overnight schedules. The 130-segment test crosses indices 63, 64 and 128.

`free_seats` uses an indexed anti-join. Each seat must have zero occupied segments in the interval. Checking the minimum free count across legs would miss cases in which different seats are free on different legs. Candidates are sorted by coach code lexicographically and then numeric seat. A passenger stays on the same seat throughout. Parties may span coaches of the same class.

## Invariants and recovery from ordinary errors

- The allocation primary key is `(journey,seat,segment)`. A second holder cannot insert that key. A unique passenger/segment key also prevents assigning one passenger two seats on the same leg.
- Composite foreign keys tie seats and bookings to the same journey and passengers to their booking. A trigger checks confirmation, class and segment bounds on insert. Service code enforces contiguous routes, full coverage, valid transitions and a constant seat per passenger. Direct arbitrary edits can still break service-level invariants.
- Foreign keys are enabled on every connection. `STRICT` tables reject incompatible types. The partial index on waiting bookings orders by journey, class and booking ID. Other indexes support PNR lookup, owner history, session expiration, train dates and allocation release.
- A new PNR has a random 96-bit suffix and a unique constraint. A collision aborts the write. A single writer transaction inserts the party and either every required allocation or none. A failed constraint, timeout or exception unwinds the transaction. A commit failure leaves rollback armed.
- Cancellation first reads a ticket belonging to the current user. It deletes allocations, marks the party cancelled, and if seats were released, processes waiting parties inside the same transaction. Cancelled bookings remain in history. A repeated cancellation fails.
- The datasets table protects completed demo loads. Seed data, like schema creation, runs inside initialization's transaction.

## Costs

Let S be seats on the run, A total allocation rows, P party size, L requested legs and W waiting parties for a run and class. Index probes cost logarithmic time in the relevant B-tree. Constants include SQL compilation and WAL writes.

| Operation | Work and memory |
|---|---|
| Resolve endpoints | Two indexed stop lookups and one journey lookup, constant result space |
| Availability | Up to S indexed range existence checks, roughly O(S log(A+2)) plus coach lookups and any ordering cost. Up to O(S) returned IDs |
| Confirm | Same candidate scan with a P limit, then P × L indexed inserts, O(P × L) persistent rows and O(P) application space |
| Waiting position | Count older waiting IDs in a partial index, O(W) worst case |
| Release | Locate by booking and delete P × L rows with index maintenance |
| Promotion | Materialize up to W candidates. In the worst case W seat searches plus successful inserts. O(W) extra memory including interval failure bounds |
| Search | Up to 100 returned run/class pairs per page, one availability calculation each, plus matching, sorting and skipped rows |

The SQL planner may sort candidates, adding O(S log S) time. The representation trades storage for direct constraint enforcement and predictable overlap behavior. See [the concurrency notes](concurrency.md) for fairness.
