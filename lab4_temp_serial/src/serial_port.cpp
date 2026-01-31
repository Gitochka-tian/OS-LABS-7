#include "serial_port.h"
#include <vector>
#include <chrono>
#include <cstring>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <unistd.h>
  #include <termios.h>
  #include <poll.h>
  #include <errno.h>
#endif

struct SerialPort::Impl {
#ifdef _WIN32
    HANDLE h{INVALID_HANDLE_VALUE};
#else
    int fd{-1};
#endif
    std::string buf;
};

SerialPort::SerialPort() : p_(new Impl) {}
SerialPort::~SerialPort() { close(); delete p_; }

static inline int baud_to_termios(int baud) {
#ifndef _WIN32
    switch (baud) {
        case 9600: return B9600;
        case 19200: return B19200;
        case 38400: return B38400;
        case 57600: return B57600;
        case 115200: return B115200;
        default: return B9600;
    }
#else
    (void)baud;
    return 0;
#endif
}

bool SerialPort::open(const std::string& path, int baud) {
    close();
#ifdef _WIN32
    std::string dev = path;
    if (dev.rfind("COM", 0) == 0) dev = "\\\\.\\" + dev; // COM10+ needs this too; safe for all
    p_->h = CreateFileA(dev.c_str(), GENERIC_READ|GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (p_->h == INVALID_HANDLE_VALUE) return false;

    DCB dcb;
    std::memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(p_->h, &dcb)) { close(); return false; }
    dcb.BaudRate = (DWORD)baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    if (!SetCommState(p_->h, &dcb)) { close(); return false; }

    COMMTIMEOUTS t;
    std::memset(&t, 0, sizeof(t));
    t.ReadIntervalTimeout = 50;
    t.ReadTotalTimeoutConstant = 50;
    t.ReadTotalTimeoutMultiplier = 0;
    t.WriteTotalTimeoutConstant = 50;
    t.WriteTotalTimeoutMultiplier = 0;
    SetCommTimeouts(p_->h, &t);

    p_->buf.clear();
    return true;
#else
    p_->fd = ::open(path.c_str(), O_RDWR | O_NOCTTY);
    if (p_->fd < 0) return false;

    termios tty;
    std::memset(&tty, 0, sizeof(tty));
    if (tcgetattr(p_->fd, &tty) != 0) { close(); return false; }

    cfmakeraw(&tty);
    int spd = baud_to_termios(baud);
    cfsetispeed(&tty, spd);
    cfsetospeed(&tty, spd);
    tty.c_cflag |= (CLOCAL | CREAD);
    tty.c_cflag &= ~CRTSCTS;

    if (tcsetattr(p_->fd, TCSANOW, &tty) != 0) { close(); return false; }

    p_->buf.clear();
    return true;
#endif
}

void SerialPort::close() {
#ifdef _WIN32
    if (p_->h != INVALID_HANDLE_VALUE) {
        CloseHandle(p_->h);
        p_->h = INVALID_HANDLE_VALUE;
    }
#else
    if (p_->fd >= 0) {
        ::close(p_->fd);
        p_->fd = -1;
    }
#endif
    p_->buf.clear();
}

bool SerialPort::is_open() const {
#ifdef _WIN32
    return p_->h != INVALID_HANDLE_VALUE;
#else
    return p_->fd >= 0;
#endif
}

bool SerialPort::read_line(std::string& out, int timeout_ms) {
    out.clear();
    if (!is_open()) return false;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 200);

    for (;;) {
        // already has a full line?
        size_t pos = p_->buf.find('\n');
        if (pos != std::string::npos) {
            std::string line = p_->buf.substr(0, pos);
            p_->buf.erase(0, pos + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            out = line;
            return true;
        }

#ifdef _WIN32
        char tmp[256];
        DWORD n = 0;
        BOOL ok = ReadFile(p_->h, tmp, (DWORD)sizeof(tmp), &n, nullptr);
        if (!ok) return false;
        if (n > 0) p_->buf.append(tmp, tmp + n);
#else
        int ms_left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (ms_left < 0) ms_left = 0;

        pollfd pfd;
        pfd.fd = p_->fd;
        pfd.events = POLLIN;
        int pr = poll(&pfd, 1, ms_left);
        if (pr < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (pr == 0) {
            // timeout
        } else {
            char tmp[256];
            ssize_t n = ::read(p_->fd, tmp, sizeof(tmp));
            if (n > 0) p_->buf.append(tmp, tmp + n);
        }
#endif

        if (std::chrono::steady_clock::now() >= deadline) return false;
    }
}

bool SerialPort::write_line(const std::string& s) {
    if (!is_open()) return false;
    std::string line = s;
    if (line.empty() || line.back() != '\n') line.push_back('\n');

#ifdef _WIN32
    DWORD written = 0;
    BOOL ok = WriteFile(p_->h, line.data(), (DWORD)line.size(), &written, nullptr);
    return ok && written == (DWORD)line.size();
#else
    const char* p = line.data();
    size_t left = line.size();
    while (left) {
        ssize_t n = ::write(p_->fd, p, left);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        p += (size_t)n;
        left -= (size_t)n;
    }
    return true;
#endif
}
