#include "db.h"
#include <sqlite3.h>

bool Db::open(const std::string& path) {
    close();
    sqlite3* db = nullptr;
    if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) return false;
    db_ = db;

    const char* sql =
        "CREATE TABLE IF NOT EXISTS temperature ("
        "  ts_ms INTEGER NOT NULL,"
        "  value REAL NOT NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_temperature_ts ON temperature(ts_ms);";

    char* err = nullptr;
    if (sqlite3_exec((sqlite3*)db_, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        if (err) sqlite3_free(err);
        return false;
    }
    return true;
}

void Db::close() {
    if (db_) {
        sqlite3_close((sqlite3*)db_);
        db_ = nullptr;
    }
}

bool Db::insert_sample(int64_t ts_ms, double temp) {
    const char* sql = "INSERT INTO temperature(ts_ms, value) VALUES (?,?);";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2((sqlite3*)db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, ts_ms);
    sqlite3_bind_double(st, 2, temp);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE;
}

bool Db::stats(int64_t from_ms, int64_t to_ms, double& avg, double& mn, double& mx, int64_t& n) {
    const char* sql =
        "SELECT AVG(value), MIN(value), MAX(value), COUNT(*) "
        "FROM temperature WHERE ts_ms BETWEEN ? AND ?;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2((sqlite3*)db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, from_ms);
    sqlite3_bind_int64(st, 2, to_ms);

    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        avg = sqlite3_column_double(st, 0);
        mn  = sqlite3_column_double(st, 1);
        mx  = sqlite3_column_double(st, 2);
        n   = sqlite3_column_int64(st, 3);
        sqlite3_finalize(st);
        return true;
    }
    sqlite3_finalize(st);
    return false;
}

bool Db::samples(int64_t from_ms, int64_t to_ms, int limit,
                 std::vector<int64_t>& out_ts,
                 std::vector<double>& out_temp) {
    out_ts.clear();
    out_temp.clear();
    if (limit <= 0) limit = 600;

    const char* sql =
        "SELECT ts_ms, value FROM temperature "
        "WHERE ts_ms BETWEEN ? AND ? "
        "ORDER BY ts_ms ASC "
        "LIMIT ?;";

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2((sqlite3*)db_, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    sqlite3_bind_int64(st, 1, from_ms);
    sqlite3_bind_int64(st, 2, to_ms);
    sqlite3_bind_int(st, 3, limit);

    while (true) {
        int rc = sqlite3_step(st);
        if (rc == SQLITE_ROW) {
            out_ts.push_back(sqlite3_column_int64(st, 0));
            out_temp.push_back(sqlite3_column_double(st, 1));
        } else if (rc == SQLITE_DONE) {
            break;
        } else {
            sqlite3_finalize(st);
            return false;
        }
    }

    sqlite3_finalize(st);
    return true;
}
