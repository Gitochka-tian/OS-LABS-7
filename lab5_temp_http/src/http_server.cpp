#include "http_server.h"
#include <cstring>
#include <thread>
#include <sstream>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "Ws2_32.lib")
  static SOCKET sock_from_ptr(void* p){ return (SOCKET)(uintptr_t)p; }
  static void* ptr_from_sock(SOCKET s){ return (void*)(uintptr_t)s; }
#else
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  #include <errno.h>
#endif

static std::string status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 500: return "Internal Server Error";
        default:  return "OK";
    }
}

static bool recv_some(
#ifdef _WIN32
    SOCKET s,
#else
    int s,
#endif
    std::string& buf
) {
    char tmp[4096];
#ifdef _WIN32
    int n = ::recv(s, tmp, (int)sizeof(tmp), 0);
#else
    int n = (int)::recv(s, tmp, sizeof(tmp), 0);
#endif
    if (n <= 0) return false;
    buf.append(tmp, tmp + n);
    return true;
}

static bool send_all(
#ifdef _WIN32
    SOCKET s,
#else
    int s,
#endif
    const std::string& data
) {
    size_t off = 0;
    while (off < data.size()) {
#ifdef _WIN32
        int n = ::send(s, data.data() + (int)off, (int)(data.size() - off), 0);
#else
        int n = (int)::send(s, data.data() + off, data.size() - off, 0);
#endif
        if (n <= 0) return false;
        off += (size_t)n;
    }
    return true;
}

static HttpRequest parse_request_line(const std::string& req) {
    HttpRequest r;
    // first line: METHOD SP URL SP HTTP/...
    size_t end = req.find("\r\n");
    std::string line = (end == std::string::npos) ? req : req.substr(0, end);

    std::istringstream iss(line);
    std::string url, httpv;
    iss >> r.method >> url >> httpv;

    size_t q = url.find('?');
    if (q == std::string::npos) {
        r.path = url;
        r.query.clear();
    } else {
        r.path = url.substr(0, q);
        r.query = url.substr(q + 1);
    }
    if (r.path.empty()) r.path = "/";
    return r;
}

static std::string build_response(const HttpResponse& resp) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << resp.status << " " << status_text(resp.status) << "\r\n";
    oss << "Content-Type: " << resp.content_type << "\r\n";
    oss << "Content-Length: " << resp.body.size() << "\r\n";
    oss << "Connection: close\r\n";
    oss << "\r\n";
    oss << resp.body;
    return oss.str();
}

HttpServer::HttpServer(int port, Handler handler)
    : port_(port), handler_(std::move(handler)) {}

HttpServer::~HttpServer() { stop(); }

bool HttpServer::start() {
    if (running_) return true;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2,2), &wsa) != 0) return false;

    SOCKET ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((u_short)port_);

    int opt = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

    if (::bind(ls, (sockaddr*)&addr, sizeof(addr)) != 0) return false;
    if (::listen(ls, 16) != 0) return false;

    listen_sock_ = ptr_from_sock(ls);
#else
    int ls = ::socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) return false;

    int opt = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port_);

    if (::bind(ls, (sockaddr*)&addr, sizeof(addr)) != 0) return false;
    if (::listen(ls, 16) != 0) return false;

    listen_fd_ = ls;
#endif

    running_ = true;

    std::thread([this]() {
        while (running_) {
#ifdef _WIN32
            SOCKET ls = sock_from_ptr(listen_sock_);
            SOCKET cs = ::accept(ls, nullptr, nullptr);
            if (cs == INVALID_SOCKET) continue;
#else
            int cs = ::accept(listen_fd_, nullptr, nullptr);
            if (cs < 0) {
                if (errno == EINTR) continue;
                continue;
            }
#endif
            std::string buf;
            buf.reserve(8192);
            // read until end of headers
            while (running_) {
                if (!recv_some(cs, buf)) break;
                if (buf.find("\r\n\r\n") != std::string::npos) break;
                if (buf.size() > 65536) break;
            }

            HttpResponse out;
            try {
                HttpRequest req = parse_request_line(buf);
                out = handler_(req);
            } catch (...) {
                out.status = 500;
                out.content_type = "text/plain; charset=utf-8";
                out.body = "server error";
            }

            std::string resp = build_response(out);
            send_all(cs, resp);

#ifdef _WIN32
            ::closesocket(cs);
#else
            ::close(cs);
#endif
        }
    }).detach();

    return true;
}

void HttpServer::stop() {
    if (!running_) return;
    running_ = false;
#ifdef _WIN32
    SOCKET ls = sock_from_ptr(listen_sock_);
    if (ls != INVALID_SOCKET) ::closesocket(ls);
    listen_sock_ = nullptr;
    WSACleanup();
#else
    if (listen_fd_ >= 0) ::close(listen_fd_);
    listen_fd_ = -1;
#endif
}
