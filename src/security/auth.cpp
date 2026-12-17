#include "railsync/security/auth.hpp"
#include <array>
#include <sodium.h>
namespace rs {
namespace {
void ensure_sodium() {
    static const int ready = sodium_init();
    if (ready < 0)
        throw Error("SECURITY", "Random source unavailable");
}
std::string hex(const unsigned char* data, size_t size) {
    std::string s(2 * size + 1, ' ');
    sodium_bin2hex(s.data(), s.size(), data, size);
    s.pop_back();
    return s;
}
std::string digest(const std::string& token) {
    ensure_sodium();
    std::array<unsigned char, crypto_generichash_BYTES> output{};
    crypto_generichash(output.data(), output.size(),
                       reinterpret_cast<const unsigned char*>(token.data()), token.size(), nullptr,
                       0);
    return hex(output.data(), output.size());
}
} // namespace
std::string random_id(size_t bytes) {
    ensure_sodium();
    std::vector<unsigned char> data(bytes);
    randombytes_buf(data.data(), data.size());
    return hex(data.data(), data.size());
}
void register_user(Database& db, const Json& p, bool admin) {
    ensure_sodium();
    auto name = code(p, "username"), pass = field(p, "password", 128);
    require(pass.size() >= 10, "Minimum password length is 10 bytes");
    char hash[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str_alg(hash, pass.data(), pass.size(), crypto_pwhash_OPSLIMIT_INTERACTIVE,
                              crypto_pwhash_MEMLIMIT_INTERACTIVE,
                              crypto_pwhash_ALG_ARGON2ID13) != 0)
        throw Error("SECURITY", "Password hashing unavailable");
    db.query("INSERT INTO users(username,password_hash,role) VALUES(?,?,?)", name, hash,
             admin ? "ADMIN" : "PASSENGER")
        .run();
}
Json login(Database& db, const Json& p, int ttl) {
    ensure_sodium();
    auto name = code(p, "username"), pass = field(p, "password", 128);
    auto s = db.query("SELECT id,password_hash,role FROM users WHERE username=?", name);
    if (!s.next() || crypto_pwhash_str_verify(s.text(1).c_str(), pass.data(), pass.size()) != 0)
        throw Error("AUTH", "Invalid credentials");
    auto id = s.number();
    auto role = s.text(2);
    // Release the read snapshot before acquiring the session write transaction.
    s.reset();
    auto token = random_id(32);
    Transaction tx(db);
    db.execute("DELETE FROM sessions WHERE expires<=unixepoch()");
    db.query("INSERT INTO sessions VALUES(?,?,unixepoch()+?)", digest(token), id, ttl).run();
    tx.commit();
    return {{"session", token}, {"role", role}, {"expires_in", ttl}};
}
User authenticate(Database& db, const std::string& token) {
    if (token.size() != 64)
        throw Error("AUTH", "Login required or session expired");
    auto q = db.query("SELECT u.id,u.role FROM users u JOIN sessions s ON u.id=s.user_id WHERE "
                      "digest=? AND expires>unixepoch()",
                      digest(token));
    if (!q.next())
        throw Error("AUTH", "Login required or session expired");
    return {q.number(), q.text(1) == "ADMIN"};
}
void logout(Database& db, const std::string& token) {
    // Validate and revoke in one statement, including concurrent logout attempts.
    db.query("DELETE FROM sessions WHERE digest=? AND expires>unixepoch()", digest(token)).run();
    if (db.changed() != 1)
        throw Error("AUTH", "Login required or session expired");
}
} // namespace rs
