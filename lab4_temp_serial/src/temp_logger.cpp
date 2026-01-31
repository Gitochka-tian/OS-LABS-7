#include "serial_port.h"
#include "lab4_util.h"
#include <iostream>
#include <string>
#include <chrono>

static void usage(const char* exe) {
    std::cout <<
    "Usage:\n"
    "  " << exe << " --port <COM3|/dev/ttyUSB0> [--baud 9600]\n"
    "  " << exe << " --stdin\n"
    "Options:\n"
    "  --raw <file>     raw measurements log (default: lab4_raw.log)\n"
    "  --hourly <file>  hourly avg log (default: lab4_hourly.log)\n"
    "  --daily <file>   daily avg log (default: lab4_daily.log)\n";
}

int main(int argc, char** argv) {
    bool use_stdin = false;
    std::string port;
    int baud = 9600;

    std::string raw_path = "lab4_raw.log";
    std::string hourly_path = "lab4_hourly.log";
    std::string daily_path = "lab4_daily.log";

    for (int i=1;i<argc;++i) {
        std::string a = argv[i];
        if (a == "--stdin") use_stdin = true;
        else if (a == "--port" && i+1<argc) port = argv[++i];
        else if (a == "--baud" && i+1<argc) baud = std::atoi(argv[++i]);
        else if (a == "--raw" && i+1<argc) raw_path = argv[++i];
        else if (a == "--hourly" && i+1<argc) hourly_path = argv[++i];
        else if (a == "--daily" && i+1<argc) daily_path = argv[++i];
        else if (a == "--help" || a == "-h") { usage(argv[0]); return 0; }
        else { std::cerr << "Unknown arg: " << a << "\n"; usage(argv[0]); return 2; }
    }

    if (!use_stdin && port.empty()) {
        std::cerr << "Need --port or --stdin\n";
        usage(argv[0]);
        return 2;
    }

    const std::string raw_lock = raw_path + ".lock";
    const std::string hourly_lock = hourly_path + ".lock";
    const std::string daily_lock = daily_path + ".lock";

    SerialPort sp;
    if (!use_stdin) {
        if (!sp.open(port, baud)) {
            std::cerr << "Failed to open port: " << port << "\n";
            return 2;
        }
        std::cout << "Reading from port: " << port << " baud=" << baud << "\n";
    } else {
        std::cout << "Reading from stdin...\n";
    }

    // current buckets
    uint64_t cur_h = 0, cur_d = 0;
    double sum_h = 0; uint64_t n_h = 0;
    double sum_d = 0; uint64_t n_d = 0;

    // prune timers (wall clock, to not rewrite file 1000 times/sec)
    uint64_t last_prune_wall = 0;

    std::string line;
    for (;;) {
        bool got = false;
        if (use_stdin) {
            if (!std::getline(std::cin, line)) break;
            got = true;
        } else {
            got = sp.read_line(line, 500);
            if (!got) continue;
        }

        uint64_t ts_ms = 0;
        double temp = 0;
        if (!parse_sample_line(line, ts_ms, temp)) continue;

        // write raw line: "<ts_ms> <iso> temp=<x>"
        {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "%llu %s temp=%.2f",
                          (unsigned long long)ts_ms, iso_local_ms(ts_ms).c_str(), temp);
            append_line_locked(raw_path, raw_lock, buf);
        }

        // bucket changes by sample time
        uint64_t h = hour_start_ms(ts_ms);
        uint64_t d = day_start_ms(ts_ms);

        if (cur_h == 0) { cur_h = h; }
        if (cur_d == 0) { cur_d = d; }

        if (h != cur_h) {
            if (n_h > 0) {
                double avg = sum_h / (double)n_h;
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%llu %s avg=%.2f n=%llu",
                              (unsigned long long)cur_h, iso_local_ms(cur_h).c_str(), avg,
                              (unsigned long long)n_h);
                append_line_locked(hourly_path, hourly_lock, buf);

                // keep last ~30 days by timestamp in file
                const uint64_t keep_ms = 30ULL * 24ULL * 3600ULL * 1000ULL;
                prune_keep_newer_than_ms(hourly_path, hourly_lock, (cur_h > keep_ms) ? (cur_h - keep_ms) : 0);
            }
            cur_h = h; sum_h = 0; n_h = 0;
        }

        if (d != cur_d) {
            if (n_d > 0) {
                double avg = sum_d / (double)n_d;
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%llu %s avg=%.2f n=%llu",
                              (unsigned long long)cur_d, iso_local_ms(cur_d).c_str(), avg,
                              (unsigned long long)n_d);
                append_line_locked(daily_path, daily_lock, buf);

                // keep only current year
                prune_keep_current_year(daily_path, daily_lock, year_of_ms(cur_d));
            }
            cur_d = d; sum_d = 0; n_d = 0;
        }

        // accumulate
        sum_h += temp; n_h += 1;
        sum_d += temp; n_d += 1;

        // prune raw: keep last 24 hours by sample time (once in a while by wall clock)
        uint64_t w = wall_now_ms();
        if (w - last_prune_wall > 5000) {
            last_prune_wall = w;
            const uint64_t keep_ms = 24ULL * 3600ULL * 1000ULL;
            uint64_t cutoff = (ts_ms > keep_ms) ? (ts_ms - keep_ms) : 0;
            prune_keep_newer_than_ms(raw_path, raw_lock, cutoff);
        }
    }

    if (!use_stdin) sp.close();
    std::cout << "Exit.\n";
    return 0;
}
