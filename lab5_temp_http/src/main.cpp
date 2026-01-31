#include <cstring>
#include "http_server.h"
#include "db.h"
#include <atomic>
#include <iostream>
#include <string>
#include <cstdint>
#include <cstdlib>
#include <cstdio>

static bool parse_line(std::string s, int64_t& ts_ms, double& temp) {
    // formats supported:
    //   "temp=23.4"
    //   "<ts_ms> temp=23.4"
    //   "<ts_ms> 23.4"
    auto strip = [&](std::string& x){
        while (!x.empty() && (x.back()=='\n'||x.back()=='\r'||x.back()==' '||x.back()=='\t')) x.pop_back();
        size_t i=0; while (i<x.size() && (x[i]==' '||x[i]=='\t')) ++i;
        if (i) x.erase(0, i);
    };
    strip(s);
    if (s.empty()) return false;

    // try prefix timestamp
    char* end = nullptr;
    long long maybe_ts = std::strtoll(s.c_str(), &end, 10);
    if (end != s.c_str()) {
        // has numeric prefix
        ts_ms = (int64_t)maybe_ts;
        while (*end==' ' || *end=='\t') ++end;
        if (strncmp(end, "temp=", 5)==0) end += 5;
        char* end2=nullptr;
        temp = std::strtod(end, &end2);
        return end2 != end;
    }

    // no ts -> use "now" on server side
    // we keep it simple: use epoch ms via C++ chrono not included; use _ftime on win? simplest: reject no-ts for now
    // For this lab, sim always sends ts anyway in virtual mode, so accept only that.
    return false;
}

static bool get_qparam_i64(const std::string& q, const std::string& key, int64_t& out) {
    // very small parser: key=value&...
    std::string pat = key + "=";
    size_t pos = q.find(pat);
    if (pos == std::string::npos) return false;
    pos += pat.size();
    size_t end = q.find('&', pos);
    std::string v = (end==std::string::npos) ? q.substr(pos) : q.substr(pos, end-pos);
    if (v.empty()) return false;
    out = std::strtoll(v.c_str(), nullptr, 10);
    return true;
}

static std::string read_file(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "";
    std::string s;
    char buf[4096];
    while (true) {
        size_t n = std::fread(buf, 1, sizeof(buf), f);
        if (n) s.append(buf, buf+n);
        if (n < sizeof(buf)) break;
    }
    std::fclose(f);
    return s;
}

int main(int argc, char** argv) {
    std::string db_path = "lab5.db";
    int port = 8080;
    std::string web_path = "lab5_temp_http/web/index.html";

    for (int i=1;i<argc;++i) {
        std::string a = argv[i];
        if (a=="--db" && i+1<argc) db_path = argv[++i];
        else if (a=="--http-port" && i+1<argc) port = std::atoi(argv[++i]);
        else if (a=="--web" && i+1<argc) web_path = argv[++i];
        else if (a=="--help" || a=="-h") {
            std::cout << "Usage: " << argv[0] << " [--db lab5.db] [--http-port 8080] [--web path]\n";
            std::cout << "Input: lines from stdin: '<ts_ms> temp=<float>'\n";
            return 0;
        } else {
            std::cerr << "Unknown arg: " << a << "\n";
            return 2;
        }
    }

    Db db;
    if (!db.open(db_path)) {
        std::cerr << "Failed to open db: " << db_path << "\n";
        return 2;
    }

    std::atomic<double> last_temp{0.0};
    std::atomic<int64_t> last_ts{0};

    HttpServer srv(port, [&](const HttpRequest& req) -> HttpResponse {
        if (req.path == "/") {
            HttpResponse r;
            r.content_type = "text/html; charset=utf-8";
            r.body = read_file(web_path);
            if (r.body.empty()) {
                r.status = 500;
                r.content_type = "text/plain; charset=utf-8";
                r.body = "index.html not found";
            }
            return r;
        }

        if (req.path == "/current") {
            HttpResponse r;
            r.content_type = "application/json; charset=utf-8";
            r.body = std::string("{\"ts_ms\":") + std::to_string(last_ts.load()) +
                     ",\"temperature\":" + std::to_string(last_temp.load()) + "}";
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
            double avg=0,mn=0,mx=0; int64_t n=0;
            bool ok = db.stats(from_ms, to_ms, avg, mn, mx, n);
            HttpResponse r;
            r.content_type = "application/json; charset=utf-8";
            if (!ok) {
                r.status = 500;
                r.body = "{\"error\":\"db\"}";
            } else {
                r.body = std::string("{\"from_ms\":") + std::to_string(from_ms) +
                         ",\"to_ms\":" + std::to_string(to_ms) +
                         ",\"n\":" + std::to_string(n) +
                         ",\"avg\":" + std::to_string(avg) +
                         ",\"min\":" + std::to_string(mn) +
                         ",\"max\":" + std::to_string(mx) + "}";
            }
            return r;
        }

        HttpResponse r;
        r.status = 404;
        r.content_type = "text/plain; charset=utf-8";
        r.body = "not found";
        return r;
    });

    if (!srv.start()) {
        std::cerr << "Failed to start http server on port " << port << "\n";
        return 2;
    }

    std::cout << "HTTP: http://localhost:" << port << "/\n";
    std::cout << "DB: " << db_path << "\n";
    std::cout << "Waiting stdin lines: '<ts_ms> temp=<float>'\n";

    std::string line;
    while (std::getline(std::cin, line)) {
        int64_t ts=0; double t=0;
        if (!parse_line(line, ts, t)) continue;
        db.insert_sample(ts, t);
        last_ts.store(ts);
        last_temp.store(t);
    }

    srv.stop();
    db.close();
    return 0;
}
