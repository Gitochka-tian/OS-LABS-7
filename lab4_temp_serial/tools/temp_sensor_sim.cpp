#include "serial_port.h"
#include "lab4_util.h"
#include <iostream>
#include <random>
#include <cmath>
#include <thread>

static void usage(const char* exe) {
    std::cout <<
    "Usage:\n"
    "  " << exe << " --stdout [options]\n"
    "  " << exe << " --port <COM5|/dev/ttyUSB0> [--baud 9600] [options]\n"
    "Options:\n"
    "  --interval-ms <int>       real sleep between samples (default 200)\n"
    "  --virtual-step-ms <int>   if set, outputs '<ts_ms> temp=..' with virtual time advancing by step\n"
    "  --base <float>            base temp (default 20)\n"
    "  --amp <float>             daily amplitude (default 6)\n"
    "  --noise <float>           noise sigma (default 0.3)\n"
    "  --seed <int>              RNG seed\n";
}

static double clamp(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

int main(int argc, char** argv) {
    bool to_stdout = false;
    std::string port;
    int baud = 9600;

    int interval_ms = 200;
    uint64_t virtual_step_ms = 0;

    double base = 20.0;
    double amp = 6.0;
    double noise = 0.3;
    uint32_t seed = (uint32_t)wall_now_ms();

    for (int i=1;i<argc;++i) {
        std::string a = argv[i];
        if (a == "--stdout") to_stdout = true;
        else if (a == "--port" && i+1<argc) port = argv[++i];
        else if (a == "--baud" && i+1<argc) baud = std::atoi(argv[++i]);
        else if (a == "--interval-ms" && i+1<argc) interval_ms = std::atoi(argv[++i]);
        else if (a == "--virtual-step-ms" && i+1<argc) virtual_step_ms = (uint64_t)std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--base" && i+1<argc) base = std::atof(argv[++i]);
        else if (a == "--amp" && i+1<argc) amp = std::atof(argv[++i]);
        else if (a == "--noise" && i+1<argc) noise = std::atof(argv[++i]);
        else if (a == "--seed" && i+1<argc) seed = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
        else if (a == "--help" || a == "-h") { usage(argv[0]); return 0; }
        else { std::cerr << "Unknown arg: " << a << "\n"; usage(argv[0]); return 2; }
    }

    if (!to_stdout && port.empty()) {
        std::cerr << "Need --stdout or --port\n";
        usage(argv[0]);
        return 2;
    }

    SerialPort sp;
    if (!to_stdout) {
        if (!sp.open(port, baud)) {
            std::cerr << "Failed to open port: " << port << "\n";
            return 2;
        }
        std::cout << "Writing to port: " << port << " baud=" << baud << "\n";
    } else {
        std::cout << "Writing to stdout...\n";
    }

    std::mt19937 rng(seed);
    std::normal_distribution<double> n01(0.0, 1.0);

    // slow drift (random walk)
    double drift = 0.0;
    double drift_step = 0.02; // ~ per sample
    uint64_t t_ms = wall_now_ms();

    for (;;) {
        uint64_t out_ts = (virtual_step_ms ? t_ms : wall_now_ms());

        // daily pattern: warmest ~15:00, coldest ~05:00
        // use local hours from timestamp
        time_t sec = (time_t)(out_ts / 1000);
        std::tm tmv{};
#ifdef _WIN32
        localtime_s(&tmv, &sec);
#else
        localtime_r(&sec, &tmv);
#endif
        double hour = (double)tmv.tm_hour + (double)tmv.tm_min/60.0 + (double)tmv.tm_sec/3600.0;
        double phase = (hour - 15.0) / 24.0;                 // peak at 15:00
        double daily = std::sin(2.0 * 3.14159265358979323846 * phase);

        // drift update
        drift += drift_step * n01(rng);
        // occasional front (rare jump)
        if ((rng() % 2000) == 0) drift += (n01(rng) > 0 ? 1.0 : -1.0);

        double temp = base + amp * daily + drift + noise * n01(rng);
        temp = clamp(temp, -25.0, 45.0);

        char buf[128];
        if (virtual_step_ms) {
            std::snprintf(buf, sizeof(buf), "%llu temp=%.2f",
                          (unsigned long long)out_ts, temp);
        } else {
            std::snprintf(buf, sizeof(buf), "temp=%.2f", temp);
        }

        if (to_stdout) {
            std::cout << buf << "\n";
            std::cout.flush();
        } else {
            if (!sp.write_line(buf)) break;
        }

        if (virtual_step_ms) t_ms += virtual_step_ms;
        std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms));
    }

    if (!to_stdout) sp.close();
    return 0;
}
