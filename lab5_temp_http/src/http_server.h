#pragma once
#include <string>
#include <functional>

struct HttpRequest {
    std::string method;
    std::string path;   // without query
    std::string query;  // after '?', may be empty
};

struct HttpResponse {
    int status = 200;
    std::string content_type = "text/plain; charset=utf-8";
    std::string body;
};

class HttpServer {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;

    HttpServer(int port, Handler handler);
    ~HttpServer();

    bool start();
    void stop();

private:
    int port_;
    Handler handler_;
    bool running_{false};

#ifdef _WIN32
    void* listen_sock_{nullptr};
#else
    int listen_fd_{-1};
#endif
};
