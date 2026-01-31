#pragma once
#include <string>
#include <cstdint>

class SerialPort {
public:
    SerialPort();
    ~SerialPort();

    bool open(const std::string& path, int baud);
    void close();
    bool is_open() const;

    // reads one text line (without \r\n). timeout_ms <=0 means "wait a bit"
    bool read_line(std::string& out, int timeout_ms);

    bool write_line(const std::string& s); // adds '\n' automatically

private:
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    struct Impl;
    Impl* p_;
};
