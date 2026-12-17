CREATE TABLE IF NOT EXISTS users(
 id INTEGER PRIMARY KEY,
 username TEXT UNIQUE NOT NULL,
 password_hash TEXT NOT NULL,
 role TEXT NOT NULL CHECK(role IN ('ADMIN','PASSENGER'))
) STRICT;
CREATE TABLE IF NOT EXISTS sessions(
 digest TEXT PRIMARY KEY,
 user_id INTEGER NOT NULL REFERENCES users(id),
 expires INTEGER NOT NULL
) STRICT;
CREATE INDEX IF NOT EXISTS expiry ON sessions(expires);

CREATE TABLE IF NOT EXISTS stations(code TEXT PRIMARY KEY, name TEXT NOT NULL) STRICT;
CREATE TABLE IF NOT EXISTS trains(code TEXT PRIMARY KEY, name TEXT NOT NULL) STRICT;
CREATE TABLE IF NOT EXISTS stops(
 train TEXT NOT NULL REFERENCES trains(code),
 idx INTEGER NOT NULL CHECK(idx>=0),
 station TEXT NOT NULL REFERENCES stations(code),
 arrival INTEGER NOT NULL CHECK(arrival>=0),
 departure INTEGER NOT NULL CHECK(departure>=arrival),
 PRIMARY KEY(train,idx), UNIQUE(train,station)
) STRICT;
CREATE INDEX IF NOT EXISTS origins ON stops(station,train);
CREATE TABLE IF NOT EXISTS journeys(
 id INTEGER PRIMARY KEY,
 train TEXT NOT NULL REFERENCES trains(code),
 date TEXT NOT NULL,
 UNIQUE(train,date)
) STRICT;
CREATE INDEX IF NOT EXISTS by_date ON journeys(date,train);
CREATE TABLE IF NOT EXISTS coaches(
 journey INTEGER NOT NULL REFERENCES journeys(id),
 code TEXT NOT NULL, class TEXT NOT NULL,
 fare INTEGER NOT NULL CHECK(fare>0),
 PRIMARY KEY(journey,code)
) STRICT;
CREATE TABLE IF NOT EXISTS seats(
 id INTEGER PRIMARY KEY, journey INTEGER NOT NULL,
 coach TEXT NOT NULL, number INTEGER NOT NULL CHECK(number>0),
 FOREIGN KEY(journey,coach) REFERENCES coaches(journey,code),
 UNIQUE(journey,coach,number), UNIQUE(journey,id)
) STRICT;

-- The monotonically increasing booking id doubles as the persistent FIFO key.
CREATE TABLE IF NOT EXISTS bookings(
 id INTEGER PRIMARY KEY, pnr TEXT NOT NULL UNIQUE,
 user_id INTEGER NOT NULL REFERENCES users(id),
 journey INTEGER NOT NULL REFERENCES journeys(id),
 class TEXT NOT NULL,
 first INTEGER NOT NULL CHECK(first>=0),
 last INTEGER NOT NULL CHECK(last>first),
 status TEXT NOT NULL CHECK(status IN ('WAITLISTED','CONFIRMED','CANCELLED')),
 created INTEGER NOT NULL DEFAULT(unixepoch()),
 UNIQUE(journey,id)
) STRICT;
CREATE INDEX IF NOT EXISTS history ON bookings(user_id,id);
CREATE INDEX IF NOT EXISTS waiting ON bookings(journey,class,id) WHERE status='WAITLISTED';
CREATE TABLE IF NOT EXISTS passengers(
 id INTEGER PRIMARY KEY, booking INTEGER NOT NULL REFERENCES bookings(id),
 name TEXT NOT NULL, UNIQUE(booking,id)
) STRICT;
CREATE TABLE IF NOT EXISTS allocations(
 journey INTEGER NOT NULL, seat INTEGER NOT NULL, segment INTEGER NOT NULL CHECK(segment>=0),
 booking INTEGER NOT NULL, passenger INTEGER NOT NULL,
 PRIMARY KEY(journey,seat,segment),
 UNIQUE(passenger,segment),
 FOREIGN KEY(journey,seat) REFERENCES seats(journey,id),
 FOREIGN KEY(journey,booking) REFERENCES bookings(journey,id),
 FOREIGN KEY(booking,passenger) REFERENCES passengers(booking,id)
) STRICT, WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS release ON allocations(booking);
CREATE TRIGGER IF NOT EXISTS valid_segment BEFORE INSERT ON allocations
WHEN NOT EXISTS(
 SELECT 1 FROM bookings b JOIN seats s ON s.id=NEW.seat
 JOIN coaches c ON c.journey=s.journey AND c.code=s.coach
 WHERE b.id=NEW.booking AND b.status='CONFIRMED' AND b.class=c.class
 AND NEW.segment>=b.first AND NEW.segment<b.last
)
BEGIN SELECT RAISE(ABORT,'invalid segment'); END;

-- Makes --seed a no-op after the first successful load.
CREATE TABLE IF NOT EXISTS datasets(name TEXT PRIMARY KEY) STRICT;
