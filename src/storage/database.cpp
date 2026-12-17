#include "railsync/storage/database.hpp"
#include "sql.hpp"
namespace rs {
namespace {
void check(int rc) {
    switch (rc & 255) {
    case SQLITE_OK:
        return;
    case SQLITE_BUSY:
    case SQLITE_LOCKED:
        throw Error("BUSY", "Storage busy, check state and retry");
    case SQLITE_CONSTRAINT:
        throw Error("CONFLICT", "Duplicate or inconsistent record");
    default:
        throw Error("DATABASE", sqlite3_errstr(rc));
    }
}
} // namespace
Statement::Statement(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    int rc = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    stmt.reset(raw);
    check(rc);
}
void Statement::bind(int i, Id n) {
    check(sqlite3_bind_int64(stmt.get(), i, n));
}
void Statement::bind(int i, std::string_view s) {
    check(sqlite3_bind_text64(stmt.get(), i, s.data(), s.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
}
bool Statement::next() {
    auto rc = sqlite3_step(stmt.get());
    if (rc == SQLITE_ROW)
        return true;
    if (rc != SQLITE_DONE)
        check(rc);
    return false;
}
void Statement::run() {
    if (next())
        throw std::logic_error("Unexpected result row");
}
void Statement::reset() {
    check(sqlite3_reset(stmt.get()));
    check(sqlite3_clear_bindings(stmt.get()));
}
Id Statement::number(int c) const {
    return sqlite3_column_int64(stmt.get(), c);
}
std::string Statement::text(int c) const {
    auto data = sqlite3_column_text(stmt.get(), c);
    return data ? reinterpret_cast<const char*>(data) : "";
}
Database::Database(const std::string& path, int busy_ms) {
    sqlite3* raw = nullptr;
    int rc =
        sqlite3_open_v2(path.c_str(), &raw,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
    handle.reset(raw);
    check(rc);
    check(sqlite3_busy_timeout(handle.get(), busy_ms));
    execute("PRAGMA foreign_keys=ON");
}
void Database::execute(const char* sql) {
    check(sqlite3_exec(handle.get(), sql, nullptr, nullptr, nullptr));
}
Id Database::inserted() const {
    return sqlite3_last_insert_rowid(handle.get());
}
int Database::changed() const {
    return sqlite3_changes(handle.get());
}
void Database::initialize(bool demo) {
    if (query("PRAGMA journal_mode=WAL").next() == false)
        throw Error("DATABASE", "Cannot configure WAL");
    auto mode = query("PRAGMA journal_mode");
    if (!mode.next() || mode.text() != "wal")
        throw Error("DATABASE", "WAL requires a writable file");
    mode.reset();
    Transaction tx(*this);
    execute(schema);
    if (demo && !query("SELECT 1 FROM datasets WHERE name='demo'").next())
        execute(seed);
    tx.commit();
}
Transaction::Transaction(Database& d, bool write) : db(d) {
    db.execute(write ? "BEGIN IMMEDIATE" : "BEGIN");
}
Transaction::~Transaction() {
    if (!committed) {
        try {
            db.execute("ROLLBACK");
        } catch (...) {
            log(Level::ERROR, "Rollback failed");
        }
    }
}
void Transaction::commit() {
    db.execute("COMMIT");
    committed = true;
}
} // namespace rs
