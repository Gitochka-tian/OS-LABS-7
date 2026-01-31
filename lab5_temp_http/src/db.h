#pragma once
#include <cstdint>
#include <string>
#include <vector>

class Db {
public:
    bool open(const std::string& path);
    void close();

    bool insert_sample(int64_t ts_ms, double temp);

    bool stats(int64_t from_ms, int64_t to_ms, double& avg, double& mn, double& mx, int64_t& n);

    // returns points sorted by ts ascending, limited
    bool samples(int64_t from_ms, int64_t to_ms, int limit,
                 std::vector<int64_t>& out_ts,
                 std::vector<double>& out_temp);

private:
    void* db_{nullptr};
};
