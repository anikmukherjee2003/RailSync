#pragma once
#include "railsync/common/common.hpp"
#include <memory>
#include <sqlite3.h>
namespace rs {
class Statement {
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt{nullptr, sqlite3_finalize};
    void bind(int index, Id n);
    void bind(int index, std::string_view s);

  public:
    Statement(sqlite3*, const char*);
    template <class... Args> void parameters(const Args&... args) {
        int i = 0;
        (bind(++i, args), ...);
        if (i != sqlite3_bind_parameter_count(stmt.get()))
            throw std::logic_error("Parameter count mismatch");
    }
    bool next();
    void run();
    void reset();
    Id number(int column = 0) const;
    std::string text(int column = 0) const;
};
class Database {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> handle{nullptr, sqlite3_close_v2};

  public:
    explicit Database(const std::string& path, int busy_ms = 5000);
    void initialize(bool demo = false);
    void execute(const char* sql);
    Statement prepare(const char* sql) {
        return Statement(handle.get(), sql);
    }
    template <class... Args> Statement query(const char* sql, const Args&... args) {
        auto s = prepare(sql);
        s.parameters(args...);
        return s;
    }
    Id inserted() const;
    int changed() const;
};
class Transaction {
    Database& db;
    bool committed = false;

  public:
    explicit Transaction(Database&, bool write = true);
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction();
    void commit();
};
} // namespace rs
