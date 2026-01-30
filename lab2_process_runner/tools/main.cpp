#include "process_runner.h"
#include <iostream>

static void usage(const char* prog) {
    std::cerr << "Usage:\n"
              << "  " << prog << " <program> [args...]\n\n"
              << "Examples:\n"
#ifdef _WIN32
              << "  " << prog << " cmd /c echo hello\n";
#else
              << "  " << prog << " /bin/echo hello\n";
#endif
}

int main(int argc, char** argv) {
    if (argc < 2) { usage(argv[0]); return 2; }

    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);

    pr::Process p;
    std::string err;

    if (!pr::spawn(args, p, &err)) {
        std::cerr << "spawn failed: " << err << "\n";
        return 1;
    }

    int code = 0;
    if (!pr::wait(p, code, &err)) {
        std::cerr << "wait failed: " << err << "\n";
        pr::close(p);
        return 1;
    }

    pr::close(p);
    std::cout << "exit_code=" << code << "\n";
    return 0;
}
