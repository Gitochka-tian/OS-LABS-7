#include "process_runner.h"
#include <sstream>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <unistd.h>
  #include <sys/wait.h>
  #include <errno.h>
  #include <string.h>
#endif

namespace pr {

static void set_err(std::string* err, const std::string& msg) {
    if (err) *err = msg;
}

#ifdef _WIN32

static std::string quote_arg(const std::string& s) {
    if (s.empty()) return "\"\"";
    bool need = false;
    for (char c : s) if (c == ' ' || c == '\t' || c == '"') { need = true; break; }
    if (!need) return s;

    std::string out = "\"";
    for (char c : s) out += (c == '"') ? "\\\"" : std::string(1, c);
    out += "\"";
    return out;
}

bool spawn(const std::vector<std::string>& args, Process& out, std::string* err_msg) {
    if (args.empty()) { set_err(err_msg, "spawn: empty args"); return false; }

    std::ostringstream cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd << ' ';
        cmd << quote_arg(args[i]);
    }
    std::string cmdline = cmd.str();

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    std::vector<char> buf(cmdline.begin(), cmdline.end());
    buf.push_back('\0');

    BOOL ok = CreateProcessA(
        nullptr, buf.data(),
        nullptr, nullptr,
        TRUE,
        0,
        nullptr,
        nullptr,
        &si, &pi
    );

    if (!ok) {
        DWORD e = GetLastError();
        std::ostringstream ss;
        ss << "CreateProcessA failed, GetLastError=" << (unsigned long)e;
        set_err(err_msg, ss.str());
        return false;
    }

    out.hProcess = pi.hProcess;
    out.hThread  = pi.hThread;
    out.pid      = pi.dwProcessId;
    return true;
}

bool wait(Process& p, int& exit_code, std::string* err_msg) {
    if (!p.hProcess) { set_err(err_msg, "wait: null process handle"); return false; }

    DWORD wr = WaitForSingleObject((HANDLE)p.hProcess, INFINITE);
    if (wr != WAIT_OBJECT_0) { set_err(err_msg, "WaitForSingleObject failed"); return false; }

    DWORD code = 0;
    if (!GetExitCodeProcess((HANDLE)p.hProcess, &code)) {
        set_err(err_msg, "GetExitCodeProcess failed");
        return false;
    }
    exit_code = (int)code;
    return true;
}

void close(Process& p) {
    if (p.hThread)  { CloseHandle((HANDLE)p.hThread);  p.hThread = nullptr; }
    if (p.hProcess) { CloseHandle((HANDLE)p.hProcess); p.hProcess = nullptr; }
    p.pid = 0;
}

#else // POSIX

static std::vector<char*> build_argv(std::vector<std::string>& storage) {
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (auto& s : storage) argv.push_back(&s[0]);
    argv.push_back(nullptr);
    return argv;
}

bool spawn(const std::vector<std::string>& args_in, Process& out, std::string* err_msg) {
    if (args_in.empty()) { set_err(err_msg, "spawn: empty args"); return false; }

    pid_t pid = fork();
    if (pid < 0) { set_err(err_msg, std::string("fork failed: ") + strerror(errno)); return false; }

    if (pid == 0) {
        std::vector<std::string> storage = args_in;
        auto argv = build_argv(storage);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    out.pid = (int)pid;
    return true;
}

bool wait(Process& p, int& exit_code, std::string* err_msg) {
    if (p.pid <= 0) { set_err(err_msg, "wait: invalid pid"); return false; }

    int status = 0;
    pid_t r = waitpid((pid_t)p.pid, &status, 0);
    if (r < 0) { set_err(err_msg, std::string("waitpid failed: ") + strerror(errno)); return false; }

    if (WIFEXITED(status)) exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) exit_code = 128 + WTERMSIG(status);
    else exit_code = -1;

    return true;
}

void close(Process& p) { p.pid = -1; }

#endif

} // namespace pr
