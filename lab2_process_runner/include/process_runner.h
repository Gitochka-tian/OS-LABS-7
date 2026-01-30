#pragma once
#include <string>
#include <vector>

namespace pr {

struct Process {
#ifdef _WIN32
    void* hProcess = nullptr;
    void* hThread  = nullptr;
    unsigned long pid = 0;
#else
    int pid = -1;
#endif
};

bool spawn(const std::vector<std::string>& args, Process& out, std::string* err_msg = nullptr);
bool wait(Process& p, int& exit_code, std::string* err_msg = nullptr);
void close(Process& p);

} // namespace pr
