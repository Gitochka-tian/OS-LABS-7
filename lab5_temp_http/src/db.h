#pragma once
#include <cstdint>
#include <string>

class Db {
public:
    bool open(const std::string& path);
    void close();

    bool insert_sample(int64_t ts_ms, double temp);
    bool stats(int64_t from_ms, int64_t to_ms, double& avg, double& mn, double& mx, int64_t& n);

private:
    void* db_{nullptr};
};
