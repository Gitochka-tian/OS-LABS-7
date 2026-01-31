#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/file.h>
  #include <sys/mman.h>
  #include <sys/stat.h>
  #include <sys/wait.h>
  #include <unistd.h>
  #include <signal.h>
#endif

static inline uint64_t now_ms_epoch() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

static inline std::string now_local_string_ms() {
    uint64_t ms = now_ms_epoch();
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
                  tmv.tm_hour, tmv.tm_min, tmv.tm_sec, msec);
    return std::string(buf);
}

static inline uint32_t my_pid() {
#ifdef _WIN32
    return (uint32_t)GetCurrentProcessId();
#else
    return (uint32_t)getpid();
#endif
}

// -------------------- FileLock (auto-release on crash) --------------------

class FileLock {
public:
    explicit FileLock(const std::string& path) : path_(path) {
#ifdef _WIN32
        h_ = CreateFileA(
            path.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (h_ == INVALID_HANDLE_VALUE) {
            std::cerr << "CreateFile failed for lock: " << path << "\n";
            std::exit(2);
        }
        std::memset(&ov_, 0, sizeof(ov_));
#else
        fd_ = ::open(path.c_str(), O_CREAT | O_RDWR, 0666);
        if (fd_ < 0) {
            std::perror("open(lock)");
            std::exit(2);
        }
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

    bool try_lock_exclusive() {
#ifdef _WIN32
        DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY;
        BOOL ok = LockFileEx(h_, flags, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov_);
        return ok != 0;
#else
        return flock(fd_, LOCK_EX | LOCK_NB) == 0;
#endif
    }

    void lock_exclusive() {
#ifdef _WIN32
        DWORD flags = LOCKFILE_EXCLUSIVE_LOCK;
        BOOL ok = LockFileEx(h_, flags, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov_);
        if (!ok) {
            std::cerr << "LockFileEx failed\n";
            std::exit(2);
        }
#else
        if (flock(fd_, LOCK_EX) != 0) {
            std::perror("flock(LOCK_EX)");
            std::exit(2);
        }
#endif
    }

    void unlock() {
#ifdef _WIN32
        UnlockFileEx(h_, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov_);
#else
        flock(fd_, LOCK_UN);
#endif
    }

    void try_unlock() {
#ifdef _WIN32
        UnlockFileEx(h_, 0, 0xFFFFFFFF, 0xFFFFFFFF, &ov_);
#else
        flock(fd_, LOCK_UN);
#endif
    }

private:
    std::string path_;
#ifdef _WIN32
    HANDLE h_{INVALID_HANDLE_VALUE};
    OVERLAPPED ov_{};
#else
    int fd_{-1};
#endif
};

// -------------------- Logger (serialize via lock) --------------------

class Logger {
public:
    Logger(const std::string& log_path, const std::string& lock_path)
        : log_path_(log_path), lock_(lock_path) {}

    void write_line(const std::string& line) {
        lock_.lock_exclusive();
        FILE* f = std::fopen(log_path_.c_str(), "ab");
        if (f) {
            std::fwrite(line.data(), 1, line.size(), f);
            std::fwrite("\n", 1, 1, f);
            std::fflush(f);
            std::fclose(f);
        }
        lock_.unlock();
    }

private:
    std::string log_path_;
    FileLock lock_;
};

// -------------------- Shared counter via shared memory --------------------

static const uint32_t MAGIC = 0xC0FFEE77;

struct SharedState {
    uint32_t magic;
    uint32_t pad;
    int64_t counter;
};

class SharedCounter {
public:
    SharedCounter(const std::string& shm_name, FileLock& counter_lock)
        : counter_lock_(counter_lock)
    {
#ifdef _WIN32
        hMap_ = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                  (DWORD)sizeof(SharedState), shm_name.c_str());
        if (!hMap_) {
            std::cerr << "CreateFileMapping failed\n";
            std::exit(2);
        }
        view_ = MapViewOfFile(hMap_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedState));
        if (!view_) {
            std::cerr << "MapViewOfFile failed\n";
            std::exit(2);
        }
        st_ = (SharedState*)view_;
#else
        int fd = shm_open(shm_name.c_str(), O_CREAT | O_RDWR, 0666);
        if (fd < 0) { std::perror("shm_open"); std::exit(2); }
        if (ftruncate(fd, (off_t)sizeof(SharedState)) != 0) { std::perror("ftruncate"); std::exit(2); }
        void* p = mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        ::close(fd);
        if (p == MAP_FAILED) { std::perror("mmap"); std::exit(2); }
        view_ = p;
        st_ = (SharedState*)view_;
#endif
        counter_lock_.lock_exclusive();
        if (st_->magic != MAGIC) {
            st_->magic = MAGIC;
            st_->counter = 0;
        }
        counter_lock_.unlock();
    }

    ~SharedCounter() {
#ifdef _WIN32
        if (view_) UnmapViewOfFile(view_);
        if (hMap_) CloseHandle(hMap_);
#else
        if (view_) munmap(view_, sizeof(SharedState));
#endif
    }

    int64_t get() {
        counter_lock_.lock_exclusive();
        int64_t v = st_->counter;
        counter_lock_.unlock();
        return v;
    }

    void set(int64_t v) {
        counter_lock_.lock_exclusive();
        st_->counter = v;
        counter_lock_.unlock();
    }

    void add(int64_t d) {
        counter_lock_.lock_exclusive();
        st_->counter += d;
        counter_lock_.unlock();
    }

    void mul(int64_t k) {
        counter_lock_.lock_exclusive();
        st_->counter *= k;
        counter_lock_.unlock();
    }

    void div(int64_t k) {
        if (k == 0) return;
        counter_lock_.lock_exclusive();
        st_->counter /= k;
        counter_lock_.unlock();
    }

private:
    FileLock& counter_lock_;
#ifdef _WIN32
    HANDLE hMap_{nullptr};
#endif
    void* view_{nullptr};
    SharedState* st_{nullptr};
};

// -------------------- Child process tracking --------------------

struct ChildProc {
#ifdef _WIN32
    PROCESS_INFORMATION pi{};
    bool running{false};
#else
    pid_t pid{-1};
#endif

    void reset() {
#ifdef _WIN32
        if (running) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        std::memset(&pi, 0, sizeof(pi));
        running = false;
#else
        pid = -1;
#endif
    }
};

static std::string quote_arg_win(const std::string& s) {
    if (s.empty()) return "\"\"";
    bool need = false;
    for (char c : s) if (c==' ' || c=='\t' || c=='"') { need = true; break; }
    if (!need) return s;
    std::string out = "\"";
    for (char c : s) out += (c=='"') ? "\\\"" : std::string(1,c);
    out += "\"";
    return out;
}

static bool child_is_running(ChildProc& c) {
#ifdef _WIN32
    if (!c.running) return false;
    DWORD wr = WaitForSingleObject(c.pi.hProcess, 0);
    if (wr == WAIT_TIMEOUT) return true;
    CloseHandle(c.pi.hThread);
    CloseHandle(c.pi.hProcess);
    c.running = false;
    return false;
#else
    if (c.pid <= 0) return false;
    int status = 0;
    pid_t r = waitpid(c.pid, &status, WNOHANG);
    if (r == 0) return true;
    if (r == c.pid) { c.pid = -1; return false; }
    c.pid = -1;
    return false;
#endif
}

static bool spawn_child(const std::vector<std::string>& args, ChildProc& out) {
#ifdef _WIN32
    std::ostringstream cmd;
    for (size_t i=0;i<args.size();++i) {
        if (i) cmd << ' ';
        cmd << quote_arg_win(args[i]);
    }
    std::string cmdline = cmd.str();
    std::vector<char> buf(cmdline.begin(), cmdline.end());
    buf.push_back('\0');

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    std::memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    std::memset(&pi, 0, sizeof(pi));

    BOOL ok = CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
    if (!ok) return false;

    out.reset();
    out.pi = pi;
    out.running = true;
    return true;
#else
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        std::vector<char*> argv;
        argv.reserve(args.size()+1);
        std::vector<std::string> storage = args;
        for (auto& s : storage) argv.push_back(&s[0]);
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    out.reset();
    out.pid = pid;
    return true;
#endif
}

// -------------------- stop handling --------------------

static std::atomic<bool> g_stop{false};

#ifdef _WIN32
static BOOL WINAPI console_handler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_CLOSE_EVENT || type == CTRL_BREAK_EVENT) {
        g_stop.store(true);
        return TRUE;
    }
    return FALSE;
}
#else
static void sig_handler(int) { g_stop.store(true); }
#endif

static void print_help() {
    std::cout <<
        "Commands:\n"
        "  set <int64>   set counter\n"
        "  get           print counter\n"
        "  quit          exit\n"
        "  help          show help\n";
}

static bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && std::memcmp(s.data(), p.data(), p.size()) == 0;
}

// -------------------- main --------------------

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleCtrlHandler(console_handler, TRUE);
#else
    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);
#endif

    std::string log_path = "lab3.log";
    bool is_child1 = false;
    bool is_child2 = false;

    for (int i=1;i<argc;++i) {
        std::string a = argv[i];
        if (a == "--log" && i+1<argc) log_path = argv[++i];
        else if (a == "--child1") is_child1 = true;
        else if (a == "--child2") is_child2 = true;
        else if (a == "--help" || a == "-h") {
            std::cout << "Usage: " << argv[0] << " [--log <path>]\n";
            return 0;
        }
    }

    const uint32_t pid = my_pid();

    const std::string log_lock_path     = log_path + ".lock";
    const std::string counter_lock_path = log_path + ".counter.lock";
    const std::string leader_lock_path  = log_path + ".leader.lock";

    Logger logger(log_path, log_lock_path);

    // (1) стартовая строка
    logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=START");

    FileLock counter_lock(counter_lock_path);

#ifdef _WIN32
    std::string shm_name = "Local\\Lab3CounterShmV1";
#else
    std::string shm_name = "/lab3_counter_shm_v1";
#endif
    SharedCounter counter(shm_name, counter_lock);

    // дочерние режимы (5a/5b)
    if (is_child1) {
        logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=CHILD1_START");
        counter.add(10);
        logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=CHILD1_EXIT");
        return 0;
    }
    if (is_child2) {
        logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=CHILD2_START");
        counter.mul(2);
        std::this_thread::sleep_for(std::chrono::seconds(2));
        counter.div(2);
        logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=CHILD2_EXIT");
        return 0;
    }

    // (2) инкремент каждые 300мс — все инстансы
    std::thread tick_thread([&]() {
        while (!g_stop.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            counter.add(1);
        }
    });

    // (3) CLI set/get
    std::thread cli_thread([&]() {
        print_help();
        std::string line;
        while (!g_stop.load() && std::getline(std::cin, line)) {
            while (!line.empty() && (line.back()=='\r' || line.back()=='\n')) line.pop_back();
            if (line.empty()) continue;

            if (line == "quit" || line == "exit") { g_stop.store(true); break; }
            if (line == "help") { print_help(); continue; }
            if (line == "get") { std::cout << "counter=" << counter.get() << "\n"; continue; }

            if (starts_with(line, "set ")) {
                const char* p = line.c_str() + 4;
                char* end = nullptr;
                long long v = std::strtoll(p, &end, 10);
                if (end == p) std::cout << "bad number\n";
                else { counter.set((int64_t)v); std::cout << "ok\n"; }
                continue;
            }

            std::cout << "unknown command (type: help)\n";
        }
        g_stop.store(true);
    });

    // (6) лидерство: только один пишет 1с и плодит копии 3с
    FileLock leader_lock(leader_lock_path);
    bool is_leader = false;

    using clock = std::chrono::steady_clock;
    auto next_log   = clock::now();
    auto next_spawn = clock::now();

    ChildProc child1, child2;

    while (!g_stop.load()) {
        if (!is_leader && leader_lock.try_lock_exclusive()) {
            is_leader = true;
            logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=LEADER_ACQUIRED");
            next_log = clock::now();
            next_spawn = clock::now();
        }

        auto now = clock::now();

        // (4) раз в 1с лог времени+pid+counter (только лидер)
        if (is_leader && now >= next_log) {
            logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) +
                              " event=TICK_1S counter=" + std::to_string(counter.get()));
            next_log += std::chrono::seconds(1);
        }

        // (5) раз в 3с запуск 2 копий (только лидер)
        if (is_leader && now >= next_spawn) {
            // child1
            if (child_is_running(child1)) {
                logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) +
                                  " event=SPAWN_SKIP child=1 reason=still_running");
            } else {
                std::vector<std::string> args = { argv[0], "--log", log_path, "--child1" };
                if (!spawn_child(args, child1))
                    logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=SPAWN_FAIL child=1");
                else
                    logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=SPAWN_OK child=1");
            }

            // child2
            if (child_is_running(child2)) {
                logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) +
                                  " event=SPAWN_SKIP child=2 reason=still_running");
            } else {
                std::vector<std::string> args = { argv[0], "--log", log_path, "--child2" };
                if (!spawn_child(args, child2))
                    logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=SPAWN_FAIL child=2");
                else
                    logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=SPAWN_OK child=2");
            }

            next_spawn += std::chrono::seconds(3);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    logger.write_line(now_local_string_ms() + " pid=" + std::to_string(pid) + " event=STOP");
    tick_thread.join();
    cli_thread.join();
    return 0;
}
