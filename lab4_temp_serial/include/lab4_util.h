#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <string>
#include <vector>
#include <chrono>
#include <ctime>
#include <algorithm>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/file.h>
  #include <unistd.h>
#endif

static inline uint64_t wall_now_ms() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
}

static inline std::string iso_local_ms(uint64_t ms) {
    time_t sec = (time_t)(ms / 1000);
    int msec = (int)(ms % 1000);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &sec);
#else
    localtime_r(&sec, &tmv);
#endif
    char buf[64];
    std::snprintf(buf, sizeof(buf),
        "%04d-%02d-%02d %02d:%02d:%02d.%03d",
        tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
        tmv.tm_hour, tmv.tm_min, tmv.tm_sec, msec
    );
    return std::string(buf);
}

static inline int year_of_ms(uint64_t ms) {
    time_t sec = (time_t)(ms / 1000);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &sec);
#else
    localtime_r(&sec, &tmv);
#endif
    return tmv.tm_year + 1900;
}

static inline uint64_t hour_start_ms(uint64_t ms) {
    time_t sec = (time_t)(ms / 1000);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &sec);
#else
    localtime_r(&sec, &tmv);
#endif
    tmv.tm_min = 0; tmv.tm_sec = 0;
    time_t h = mktime(&tmv);
    return (uint64_t)h * 1000ULL;
}

static inline uint64_t day_start_ms(uint64_t ms) {
    time_t sec = (time_t)(ms / 1000);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &sec);
#else
    localtime_r(&sec, &tmv);
#endif
    tmv.tm_hour = 0; tmv.tm_min = 0; tmv.tm_sec = 0;
    time_t d = mktime(&tmv);
    return (uint64_t)d * 1000ULL;
}

static inline void rstrip(std::string& s) {
    while (!s.empty() && (s.back()=='\n' || s.back()=='\r' || s.back()==' ' || s.back()=='\t'))
        s.pop_back();
}
static inline void lstrip(std::string& s) {
    size_t i=0;
    while (i<s.size() && (s[i]==' ' || s[i]=='\t')) ++i;
    if (i) s.erase(0, i);
}
static inline void strip(std::string& s) { lstrip(s); rstrip(s); }

class FileLock {
public:
    explicit FileLock(const std::string& path) : path_(path) {
#ifdef _WIN32
        h_ = CreateFileA(path.c_str(), GENERIC_READ|GENERIC_WRITE,
                         FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h_ == INVALID_HANDLE_VALUE) { std::fprintf(stderr, "lock open failed: %s\n", path.c_str()); std::exit(2); }
        std::memset(&ov_, 0, sizeof(ov_));
#else
        fd_ = ::open(path.c_str(), O_CREAT|O_RDWR, 0666);
        if (fd_ < 0) { std::perror("open(lock)"); std::exit(2); }
#endif
    }
    ~FileLock() {
        try_unlock();
#ifdef _WIN32
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
#else
        if (fd_ >= 0) ::close(fd_);
#endif
    }
    void lock_ex() {
#ifdef _WIN32
        DWORD flags = LOCKFILE_EXCLUSIVE_LOCK;
        if (!LockFileEx(h_, flags, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov_)) {
            std::fprintf(stderr, "LockFileEx failed\n"); std::exit(2);
        }
#else
        if (flock(fd_, LOCK_EX) != 0) { std::perror("flock(LOCK_EX)"); std::exit(2); }
#endif
    }
    void unlock() {
#ifdef _WIN32
        UnlockFileEx(h_, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov_);
#else
        flock(fd_, LOCK_UN);
#endif
    }
    void try_unlock() { unlock(); }

private:
    std::string path_;
#ifdef _WIN32
    HANDLE h_{INVALID_HANDLE_VALUE};
    OVERLAPPED ov_{};
#else
    int fd_{-1};
#endif
};

static inline void append_line_locked(const std::string& path, const std::string& lockpath, const std::string& line) {
    FileLock lk(lockpath);
    lk.lock_ex();
    FILE* f = std::fopen(path.c_str(), "ab");
    if (f) {
        std::fwrite(line.data(), 1, line.size(), f);
        std::fwrite("\n", 1, 1, f);
        std::fflush(f);
        std::fclose(f);
    }
    lk.unlock();
}

static inline bool parse_u64_prefix(const std::string& s, uint64_t& out) {
    size_t i=0;
    while (i<s.size() && (s[i]==' ' || s[i]=='\t')) ++i;
    if (i>=s.size() || s[i]<'0' || s[i]>'9') return false;
    uint64_t v=0;
    while (i<s.size() && s[i]>='0' && s[i]<='9') {
        v = v*10 + (uint64_t)(s[i]-'0');
        ++i;
    }
    out = v;
    return true;
}

static inline bool parse_temp_any(const std::string& s, double& temp_out) {
    // accepts: "23.4" or "temp=23.4" or "... temp=23.4"
    const char* p = s.c_str();
    const char* found = std::strstr(p, "temp=");
    if (found) p = found + 5;
    char* end = nullptr;
    double v = std::strtod(p, &end);
    if (end == p) return false;
    temp_out = v;
    return true;
}

static inline bool parse_sample_line(std::string line, uint64_t& ts_ms, double& temp) {
    strip(line);
    if (line.empty()) return false;

    uint64_t prefix = 0;
    if (parse_u64_prefix(line, prefix)) {
        ts_ms = prefix;
        // temp after prefix
        size_t sp = line.find_first_of(" \t");
        std::string rest = (sp==std::string::npos) ? "" : line.substr(sp+1);
        strip(rest);
        if (rest.empty()) return false;
        if (!parse_temp_any(rest, temp)) return false;
        return true;
    }

    ts_ms = wall_now_ms();
    if (!parse_temp_any(line, temp)) return false;
    return true;
}

static inline void prune_keep_newer_than_ms(const std::string& path, const std::string& lockpath, uint64_t cutoff_ms) {
    FileLock lk(lockpath);
    lk.lock_ex();

    FILE* in = std::fopen(path.c_str(), "rb");
    if (!in) { lk.unlock(); return; }

    std::string tmp = path + ".tmp";
    FILE* out = std::fopen(tmp.c_str(), "wb");
    if (!out) { std::fclose(in); lk.unlock(); return; }

    char buf[4096];
    std::string line;
    line.reserve(256);

    auto flush_line = [&](const std::string& ln) {
        std::fwrite(ln.data(), 1, ln.size(), out);
        std::fwrite("\n", 1, 1, out);
    };

    while (std::fgets(buf, (int)sizeof(buf), in)) {
        line = buf;
        rstrip(line);
        uint64_t ts = 0;
        if (!parse_u64_prefix(line, ts)) continue; // malformed -> drop
        if (ts >= cutoff_ms) flush_line(line);
    }

    std::fflush(out);
    std::fclose(out);
    std::fclose(in);

#ifdef _WIN32
    std::remove(path.c_str());
#endif
    std::rename(tmp.c_str(), path.c_str());
    lk.unlock();
}

static inline void prune_keep_current_year(const std::string& path, const std::string& lockpath, int year) {
    FileLock lk(lockpath);
    lk.lock_ex();

    FILE* in = std::fopen(path.c_str(), "rb");
    if (!in) { lk.unlock(); return; }

    std::string tmp = path + ".tmp";
    FILE* out = std::fopen(tmp.c_str(), "wb");
    if (!out) { std::fclose(in); lk.unlock(); return; }

    char buf[4096];
    std::string line;

    auto flush_line = [&](const std::string& ln) {
        std::fwrite(ln.data(), 1, ln.size(), out);
        std::fwrite("\n", 1, 1, out);
    };

    while (std::fgets(buf, (int)sizeof(buf), in)) {
        line = buf;
        rstrip(line);
        uint64_t ts = 0;
        if (!parse_u64_prefix(line, ts)) continue;
        if (year_of_ms(ts) == year) flush_line(line);
    }

    std::fflush(out);
    std::fclose(out);
    std::fclose(in);

#ifdef _WIN32
    std::remove(path.c_str());
#endif
    std::rename(tmp.c_str(), path.c_str());
    lk.unlock();
}
