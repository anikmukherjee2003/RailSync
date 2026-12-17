# RailSync interview practice

## Modeling and consistency

1. **What is the smallest reservable resource?** A physical seat on one elementary segment of a dated journey.
2. **Why does a booking ending at C coexist with one starting at C?** The destination index is excluded, so the two sets of occupied segments are disjoint.
3. **Can a free seat on every leg guarantee a ticket?** No. One common seat must span the entire interval.
4. **How is seat selection repeatable?** Available rows are ordered by coach code, then seat number. Passenger IDs follow input order.
5. **What happens at segment 64?** It is an ordinary integer key. There is no fixed-width bit shift or special boundary case.
6. **What stops a reversed trip?** The two stop aliases must belong to the same train with strictly increasing indices.
7. **Why disallow repeat visits to a station?** A station code then resolves to exactly one stop on a train.
8. **Why freeze a published route?** Existing allocations use its stop indices. Reordering could change the physical meaning of every ticket.
9. **Why store times as minute offsets?** Increasing offsets can cross midnight while keeping a single origin date.
10. **How is the total price computed?** Class rate in paise times leg count times passenger count.
11. **Where is capacity stored?** Each coach has one row in seats per physical seat. Counting those rows yields capacity.
12. **What protects against overlapping reservations?** The allocation primary key on journey, seat and segment rejects a duplicate occupied coordinate.
13. **What does the passenger uniqueness key add?** A passenger cannot hold two seats on the same segment.
14. **Can the schema alone prove full coverage?** No. The service writes every leg atomically and tests query coverage and seat consistency.
15. **How do composite foreign keys help?** They prevent cross-journey seat references and attaching another booking's passenger.
16. **Why use BEGIN IMMEDIATE?** It acquires writer access before checking free inventory, closing the read-to-write race.
17. **What if the third segment insert fails?** The transaction guard rolls back the whole booking, including previous inserts.
18. **Why keep a read transaction around search?** All class availability queries should see one database snapshot.
19. **Can an availability reply promise a future seat?** No. Another writer can commit before booking begins.
20. **What changes when SQLite uses WAL?** Readers can usually continue on a snapshot while a writer appends changes. Writers still serialize.

## Waiting and cancellation

21. **Why is a new booking initially WAITLISTED?** It starts with no seat ownership and transitions only when a complete fit is available.
22. **What if the party exceeds all seats in its class?** Validation rejects a permanently impossible request.
23. **Where is FIFO persisted?** Waiting bookings are indexed by journey, class and increasing booking ID.
24. **What does position count?** Earlier and current waiting bookings in the same journey and class, including unrelated intervals.
25. **Can the third group move ahead of the first?** Yes, if earlier groups cannot fit and the third can.
26. **Which requests risk starvation?** Large groups and long trips can repeatedly lose free capacity to shorter or smaller parties.
27. **Why restrict promotion to intersecting trips?** A cancellation changes availability only on its released legs.
28. **Why materialize candidates before updating?** Updating status changes membership in the index being scanned.
29. **Why remember failed group sizes?** Free seats only decrease during one pass, making equal or larger groups on the same interval impossible.
30. **How does a double cancellation behave?** The second writer reads CANCELLED, returns CONFLICT and releases nothing.
31. **Why does cancelling a waiting ticket skip promotion?** It releases no inventory and the policy already skips unsatisfied parties.
32. **How are duplicate promotions prevented?** One writer at a time plus a guarded WAITLISTED update and an affected-row check.

## C++, networking and synchronization

33. **Who closes a moved socket?** The new owner. The moved-from object holds -1.
34. **Why use unique pointers with custom deleters?** SQLite handles require finalize and close functions instead of C++ delete.
35. **Why bind with SQLITE_TRANSIENT?** SQLite copies text before the caller's temporary string can expire.
36. **Why does a worker keep a thread-local connection?** It avoids cross-thread handle sharing and repeated opens per connection.
37. **How does the pool avoid spinning?** A condition variable wakes on queue changes and shutdown, then rechecks its predicate.
38. **Why release the queue mutex before executing?** Slow network and database work must not block submission or other dequeues.
39. **Where does a throwing task's exception go?** A packaged task stores it in its shared state for retrieval through a future.
40. **What happens when admission fills?** The listener tries an OVERLOADED response and closes the excess socket.
41. **What prevents a lock cycle?** Submission takes registry then queue. Workers drop queue before registry. SQL runs outside both.
42. **Why use signalfd?** The listener can wait for termination and socket events in the same poll loop without asynchronous handler logic.
43. **How are idle workers released on shutdown?** The registry interrupts socket reads, pool closure wakes sleepers and the owner joins workers.
44. **Why is one recv insufficient?** TCP can split even the four-byte header across reads.
45. **Why convert the header with htonl and ntohl?** Both peers must interpret the same unsigned big-endian byte count.
46. **How does a slow drip fail?** One absolute deadline covers the whole header and body, regardless of incremental progress.
47. **How does the server survive a broken-peer send?** MSG_NOSIGNAL avoids SIGPIPE and the send loop reports the error.
48. **Why check SO_ERROR after poll on connect?** A writable descriptor can indicate completion with failure.
49. **Why avoid replay on reconnect?** The server may already have committed. A request ID only correlates the reply.
50. **What limits recursive JSON input?** A quote-aware depth check before parsing and a maximum frame length.

## Security and measurement

51. **How is admin self-registration prevented?** Public registration always chooses PASSENGER. Only local bootstrap creates an administrator.
52. **What is stored for passwords?** A libsodium Argon2id encoded hash with salt and cost parameters.
53. **What is stored for session lookup?** A digest of a cryptographically random 32-byte token, user ID and expiry.
54. **What happens to expired sessions before cleanup?** Authentication filters them out by expiry time. Login deletes expired rows.
55. **Can an administrator cancel another user's ticket?** No. Booking access uses the authenticated owner even for administrators.
56. **Why does logging omit payloads?** They contain passwords and passenger data. The logger uses IDs, operation names and safe codes.
57. **Why compare initial confirmations with total throughput?** Waiting requests count as completed operations without obtaining a seat.
58. **Why differ between server and benchmark latency?** The benchmark includes TCP setup, queue time and reply transfer. Server dispatch timing excludes them.
59. **Why isolate each benchmark database?** Leftover tickets would change occupancy and queue lengths for later configurations.
60. **What does a passing ThreadSanitizer run establish?** No instrumented race was reported on the exercised paths. Database consistency still needs explicit invariant tests.
