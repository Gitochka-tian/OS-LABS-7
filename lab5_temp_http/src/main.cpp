// lab5_temp_http/src/main.cpp
#include "db.h"

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <atomic>
#include <vector>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "Ws2_32.lib")
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

// ------------------------ utils ------------------------

static inline void rstrip_crlf(std::string& s) {
    while (!s.empty() && (s.back()=='\n' || s.back()=='\r')) s.pop_back();
}

static inline int64_t now_ms() {
#ifdef _WIN32
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    // FILETIME is 100-ns since 1601-01-01
    uint64_t t100 = u.QuadPart;
    uint64_t ms = (t100 / 10000ULL);
    // convert to Unix epoch
    const uint64_t EPOCH_DIFF_MS = 11644473600000ULL;
    if (ms < EPOCH_DIFF_MS) return 0;
    return (int64_t)(ms - EPOCH_DIFF_MS);
#else
    struct timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
#endif
}

// parse line like: "<ts_ms> temp=<float>"  (extra tokens allowed)
static bool parse_line(std::string line, int64_t& ts_ms, double& temp) {
    rstrip_crlf(line);
    if (line.empty()) return false;

    const char* p = line.c_str();
    char* end = nullptr;

    errno = 0;
    long long t = std::strtoll(p, &end, 10);
    if (errno != 0 || end == p) return false;

    ts_ms = (int64_t)t;

    // skip spaces
    while (*end && std::isspace((unsigned char)*end)) end++;

    // allow optional "temp="
    if (*end) {
        if (strncmp(end, "temp=", 5) == 0) end += 5;
    }

    errno = 0;
    char* end2 = nullptr;
    double v = std::strtod(end, &end2);
    if (errno != 0 || end2 == end) return false;

    temp = v;
    return true;
}

static bool read_file_all(const std::string& path, std::string& out) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

// ------------------------ HTTP structs ------------------------

struct HttpRequest {
    std::string method;
    std::string path;
    std::string query;
};

struct HttpResponse {
    int status = 200;
    std::string content_type = "text/plain; charset=utf-8";
    std::string body;
};

static std::string status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 500: return "Internal Server Error";
        default:  return "OK";
    }
}

static bool parse_http_request_line(const std::string& line, HttpRequest& req) {
    // "GET /path?query HTTP/1.1"
    std::istringstream iss(line);
    std::string target, ver;
    if (!(iss >> req.method >> target >> ver)) return false;

    // split target into path and query
    size_t q = target.find('?');
    if (q == std::string::npos) {
        req.path = target;
        req.query.clear();
    } else {
        req.path = target.substr(0, q);
        req.query = target.substr(q + 1);
    }
    return true;
}

static bool get_qparam_i64(const std::string& q, const std::string& key, int64_t& out) {
    std::string pat = key + "=";
    size_t pos = q.find(pat);
    if (pos == std::string::npos) return false;
    pos += pat.size();
    size_t end = q.find('&', pos);
    std::string v = (end==std::string::npos) ? q.substr(pos) : q.substr(pos, end-pos);
    if (v.empty()) return false;

    char* e = nullptr;
    errno = 0;
    long long x = std::strtoll(v.c_str(), &e, 10);
    if (errno != 0 || e == v.c_str()) return false;
    out = (int64_t)x;
    return true;
}

static bool get_qparam_i32(const std::string& q, const std::string& key, int& out) {
    std::string pat = key + "=";
    size_t pos = q.find(pat);
    if (pos == std::string::npos) return false;
    pos += pat.size();
    size_t end = q.find('&', pos);
    std::string v = (end==std::string::npos) ? q.substr(pos) : q.substr(pos, end-pos);
    if (v.empty()) return false;
    out = std::atoi(v.c_str());
    return true;
}

static std::string json_escape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\\': o += "\\\\"; break;
            case '"':  o += "\\\""; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:   o += c; break;
        }
    }
    return o;
}

// ------------------------ socket helpers ------------------------

static void closesock_cross(int s) {
#ifdef _WIN32
    closesocket((SOCKET)s);
#else
    close(s);
#endif
}

static bool send_all(int s, const char* data, size_t n) {
    while (n > 0) {
#ifdef _WIN32
        int sent = send((SOCKET)s, data, (int)n, 0);
#else
        ssize_t sent = send(s, data, n, 0);
#endif
        if (sent <= 0) return false;
        data += sent;
        n -= (size_t)sent;
    }
    return true;
}

static bool recv_line(int s, std::string& line) {
    line.clear();
    char c = 0;
    while (true) {
#ifdef _WIN32
        int r = recv((SOCKET)s, &c, 1, 0);
#else
        ssize_t r = recv(s, &c, 1, 0);
#endif
        if (r <= 0) return false;
        if (c == '\n') break;
        if (c != '\r') line.push_back(c);
        if (line.size() > 8192) return false;
    }
    return true;
}

// ------------------------ main ------------------------

int main(int argc, char** argv) {
    std::string db_path = "lab5.db";
    int http_port = 8080;
    std::string web_root = "lab5_temp_http/web";
    // when running from build/bin, web_root might not resolve; allow override by --web
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--db" && i + 1 < argc) db_path = argv[++i];
        else if (a == "--http-port" && i + 1 < argc) http_port = std::atoi(argv[++i]);
        else if (a == "--web" && i + 1 < argc) web_root = argv[++i];
        else if (a == "--help") {
            std::cout
                << "Usage:\n"
                << "  lab5_temp_http --db lab5.db --http-port 8090 [--web lab5_temp_http/web]\n"
                << "Reads from stdin lines: <ts_ms> temp=<float>\n"
                << "HTTP:\n"
                << "  GET /            (web ui)\n"
                << "  GET /current     (json)\n"
                << "  GET /stats?from_ms=..&to_ms=..\n"
                << "  GET /samples?from_ms=..&to_ms=..&limit=600\n";
            return 0;
        }
    }

#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2,2), &wsa) != 0) {
        std::cerr << "WSAStartup failed\n";
        return 2;
    }
#endif

    Db db;
    if (!db.open(db_path)) {
        std::cerr << "DB open failed: " << db_path << "\n";
        return 2;
    }

    // shared current state in memory
    std::atomic<int64_t> cur_ts{0};
    std::atomic<double>  cur_temp{0.0};

    // stdin reader thread
    std::thread t_in([&](){
        std::string line;
        while (std::getline(std::cin, line)) {
            int64_t ts = 0; double tv = 0.0;
            if (!parse_line(line, ts, tv)) continue;
            cur_ts.store(ts, std::memory_order_relaxed);
            cur_temp.store(tv, std::memory_order_relaxed);
            (void)db.insert_sample(ts, tv);
        }
    });

    // listen socket
    int ls = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        std::cerr << "socket failed\n";
        return 2;
    }

    int opt = 1;
#ifdef _WIN32
    setsockopt((SOCKET)ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
#else
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)http_port);

    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) != 0) {
        std::cerr << "bind failed (port busy?): " << http_port << "\n";
        closesock_cross(ls);
        return 2;
    }

    if (listen(ls, 16) != 0) {
        std::cerr << "listen failed\n";
        closesock_cross(ls);
        return 2;
    }

    std::cout << "HTTP server: http://localhost:" << http_port << "/\n";
    std::cout << "Waiting stdin: '<ts_ms> temp=<float>' ...\n";

    auto handle = [&](const HttpRequest& req) -> HttpResponse {
        // web ui
        if (req.path == "/" || req.path == "/index.html") {
            std::string html;
            std::string p1 = web_root + "/index.html";
            if (!read_file_all(p1, html)) {
                // fallback: try local "web/index.html" for convenience
                read_file_all("web/index.html", html);
            }
            if (html.empty()) {
                HttpResponse r;
                r.status = 404;
                r.content_type = "text/plain; charset=utf-8";
                r.body = "index.html not found";
                return r;
            }
            HttpResponse r;
            r.content_type = "text/html; charset=utf-8";
            r.body = std::move(html);
            return r;
        }

        if (req.path == "/current") {
            int64_t ts = cur_ts.load(std::memory_order_relaxed);
            double tv  = cur_temp.load(std::memory_order_relaxed);

            HttpResponse r;
            r.content_type = "application/json; charset=utf-8";
            r.body = std::string("{\"ts_ms\":") + std::to_string(ts)
                   + ",\"temperature\":" + std::to_string(tv) + "}";
            return r;
        }

        if (req.path == "/stats") {
            int64_t from_ms=0, to_ms=0;
            if (!get_qparam_i64(req.query, "from_ms", from_ms) || !get_qparam_i64(req.query, "to_ms", to_ms)) {
                HttpResponse r;
                r.status = 400;
                r.content_type = "application/json; charset=utf-8";
                r.body = "{\"error\":\"need from_ms and to_ms\"}";
                return r;
            }
            double avg=0, mn=0, mx=0; int64_t n=0;
            if (!db.stats(from_ms, to_ms, avg, mn, mx, n)) {
                HttpResponse r;
                r.status = 500;
                r.content_type = "application/json; charset=utf-8";
                r.body = "{\"error\":\"db\"}";
                return r;
            }
            HttpResponse r;
            r.content_type = "application/json; charset=utf-8";
            r.body = std::string("{\"from_ms\":") + std::to_string(from_ms)
                   + ",\"to_ms\":" + std::to_string(to_ms)
                   + ",\"n\":" + std::to_string(n)
                   + ",\"avg\":" + std::to_string(avg)
                   + ",\"min\":" + std::to_string(mn)
                   + ",\"max\":" + std::to_string(mx)
                   + "}";
            return r;
        }

        if (req.path == "/samples") {
            int64_t from_ms=0, to_ms=0;
            int limit = 600;
            if (!get_qparam_i64(req.query, "from_ms", from_ms) || !get_qparam_i64(req.query, "to_ms", to_ms)) {
                HttpResponse r;
                r.status = 400;
                r.content_type = "application/json; charset=utf-8";
                r.body = "{\"error\":\"need from_ms and to_ms\"}";
                return r;
            }
            (void)get_qparam_i32(req.query, "limit", limit);

            std::vector<int64_t> ts;
            std::vector<double>  tv;
            if (!db.samples(from_ms, to_ms, limit, ts, tv)) {
                HttpResponse r;
                r.status = 500;
                r.content_type = "application/json; charset=utf-8";
                r.body = "{\"error\":\"db\"}";
                return r;
            }

            std::string body;
            body.reserve(ts.size()*32 + 32);
            body += "{\"points\":[";
            for (size_t i=0;i<ts.size();++i) {
                if (i) body += ",";
                body += "[";
                body += std::to_string(ts[i]);
                body += ",";
                body += std::to_string(tv[i]);
                body += "]";
            }
            body += "]}";

            HttpResponse r;
            r.content_type = "application/json; charset=utf-8";
            r.body = std::move(body);
            return r;
        }

        HttpResponse r;
        r.status = 404;
        r.content_type = "text/plain; charset=utf-8";
        r.body = "not found";
        return r;
    };

    while (true) {
        sockaddr_in cli{};
#ifdef _WIN32
        int clen = sizeof(cli);
        SOCKET cs = accept((SOCKET)ls, (sockaddr*)&cli, &clen);
        if (cs == INVALID_SOCKET) continue;
        int s = (int)cs;
#else
        socklen_t clen = sizeof(cli);
        int s = accept(ls, (sockaddr*)&cli, &clen);
        if (s < 0) continue;
#endif

        // read request line
        std::string line;
        if (!recv_line(s, line)) { closesock_cross(s); continue; }

        HttpRequest req;
        if (!parse_http_request_line(line, req)) { closesock_cross(s); continue; }

        // read headers until blank line
        while (true) {
            std::string h;
            if (!recv_line(s, h)) { break; }
            if (h.empty()) break;
        }

        HttpResponse resp = handle(req);

        std::string hdr;
        hdr.reserve(256);
        hdr += "HTTP/1.1 " + std::to_string(resp.status) + " " + status_text(resp.status) + "\r\n";
        hdr += "Content-Type: " + resp.content_type + "\r\n";
        hdr += "Content-Length: " + std::to_string(resp.body.size()) + "\r\n";
        hdr += "Connection: close\r\n\r\n";

        (void)send_all(s, hdr.c_str(), hdr.size());
        (void)send_all(s, resp.body.c_str(), resp.body.size());

        closesock_cross(s);
    }

    // unreachable, but keep it clean
    db.close();
#ifdef _WIN32
    WSACleanup();
#endif
    t_in.join();
    return 0;
}
