# TCP protocol v1

Each frame starts with a four-byte unsigned big-endian length, excluding the header. The payload is 1–262144 bytes of UTF-8 JSON. Requests allow up to 24 nesting levels. TCP may split or combine frames. A worker returns replies in request order on one connection. The read deadline covers header and payload together. Invalid lengths produce a best-effort SIZE error and close. Malformed JSON with a valid frame length can be followed by another frame.

```json
{
  "version": 1,
  "request_id": "demo-1",
  "operation": "book_ticket",
  "session": "<token from login>",
  "payload": {
    "journey_id": 1,
    "source": "HWH",
    "destination": "DGR",
    "class": "CC",
    "passengers": [{"name": "Mira Roy"}]
  }
}
```

Every request needs an object payload. Session may be omitted for `register` and `login`. Codes are case-sensitive ASCII letters, digits, underscore, dot or hyphen, 1–32 bytes. Use a code for request IDs and operations. IDs are logged and echoed only. Never put credentials or personal data there. Sending a second booking with the same ID can create a second ticket.

A successful reply carries `request_id`, `success: true` and `data`. For example, logging out returns `{"request_id":"demo-2","success":true,"data":{}}`. Errors carry `success: false` and `error` with `code` and `message`. Unreadable or unvalidated IDs yield an empty ID. Unknown extra payload keys are ignored. Public registration always creates a passenger.

## Operations

| Operation | Payload fields | Result |
|---|---|---|
| register | username code, password 10–128 bytes | Passenger role |
| login | username, password | 64-hex session, role and expires_in seconds |
| logout | empty | Revokes presented session |
| search | source, destination, date, optional class and offset | Up to 100 run/class rows including journey_id, available, capacity, fare_paise, departure and arrival |
| route | train | Ordered station codes, names, indices and times |
| availability | journey_id, source, destination, class | Inventory and one-passenger interval fare |
| book_ticket | Same as availability plus passengers array of 1–12 objects with name | PNR, party, status, itinerary, total_paise, created time, assigned seats or waiting position |
| pnr | pnr | Owner's current booking details |
| cancel | pnr | Owner's whole ticket changes to CANCELLED |
| history | optional before booking ID | Newest 50 summaries with smaller IDs. Pass the last ID for another page |
| add_station | station, name | Admin creates station |
| add_train / update_train | train, name | Admin creates or renames a service |
| set_route | train, stops | Admin replaces stops and schedule before any run |
| create_journey | train, date, coaches | Admin creates run and inventory, returns journey_id |
| metrics | empty | Admin process counters |

Dates are valid Gregorian `YYYY-MM-DD` train origin dates. Times are integer minutes from midnight on that date, including offsets past midnight. Use 2–512 unique stops, increasing arrival after previous departure and departure at or after arrival, up to 43200 minutes. Names are nonblank and at most 80 bytes. Control characters are rejected. IDs must be positive integers. Use 1–32 coaches, each with a unique code and 1–200 seats. Prices range from 1 to 10000000 paise per passenger per elementary segment. Use one price per class on a run.

Example payloads for a new service using existing stations follow.

```json
{"train":"NX","name":"Night Express"}
```
```json
{"train":"NX","stops":[{"station":"HWH","arrival":1320,"departure":1320},{"station":"DHN","arrival":1575,"departure":1575}]}
```
```json
{"train":"NX","date":"2030-01-16","coaches":[{"coach":"S1","class":"SL","capacity":72,"fare_paise":16000}]}
```

## Non-interactive client

Use `--host` and `--port` before the operation. A missing payload defaults to `{}`. Pass `-` to read one line from stdin. The CLI emits the complete reply including a raw token on successful scripted login. Keep shell tracing off. This example uses Python for JSON quoting and keeps passwords out of command arguments.

```bash
client=./build/release/railsync_client
credentials() {
  python3 -c 'import getpass,json; print(json.dumps(dict(username="traveller",password=getpass.getpass())))'
}
credentials | "$client" register -
RAILSYNC_SESSION=$(credentials | "$client" login - | python3 -c 'import sys,json; print(json.load(sys.stdin)["data"]["session"])')
export RAILSYNC_SESSION
"$client" search '{"source":"HWH","destination":"DHN","date":"2030-01-15"}'
"$client" book_ticket '{"journey_id":1,"source":"HWH","destination":"DGR","class":"CC","passengers":[{"name":"Mira Roy"}]}'
"$client" history
"$client" logout
unset RAILSYNC_SESSION
```

CLI exits 0 on success, 2 for a structured unsuccessful reply and 1 on local or network failure. A new connection is established per CLI command. A lost reply may follow a commit. Inspect history before deciding whether to resubmit.

| Error | Interpretation |
|---|---|
| INVALID | Check types, fields, stop order, capacity or protocol version |
| AUTH / FORBIDDEN | Log in again or use the appropriate role |
| NOT_FOUND | No matching PNR for this user |
| CONFLICT | Duplicate, illegal transition or integrity conflict |
| BUSY | Writer or storage contention exceeded a limit |
| SIZE / OVERLOADED | Invalid size or exhausted admission capacity. The peer may also observe a disconnect |
| DATABASE / SECURITY / INTERNAL | Inspect server logs and local resources |

A waitlisted booking succeeds. It occupies no seats. A group larger than the entire class is invalid.
