#include "dashboard_run.hpp"
#include "options.hpp"
#include <arpa/inet.h>
#include <csignal>
#include <fstream>
#include <sstream>
#include <unistd.h>

using namespace std;
using namespace options;

// Serve local assets and simulation data without exposing filesystem paths.
void serve(int fd, int port)
{
    timeval timeout{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    string req;
    char buf[2048];
    while (req.find("\r\n\r\n") == string::npos) {
        auto n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0 || req.size() > 8192) return;
        req.append(buf, n);
    }
    istringstream input(req);
    string verb, path, status = "200 OK", type = "text/plain", data;
    input >> verb >> path;
    if (verb != "GET" ||
        req.find("\r\nHost: 127.0.0.1:" + to_string(port) + "\r\n") == string::npos)
        return;
    try {
        if (path.rfind("/run?", 0) == 0) {
            type = "application/json";
            data = simulateRun(path.substr(5));
        } else if (path == "/" || path == "/style.css" || path == "/app.js" || path == "/lab.js" ||
                   path == "/engine.js" || path == "/lab.css") {
            type = path == "/"                                    ? "text/html"
                   : (path == "/style.css" || path == "/lab.css") ? "text/css"
                                                                  : "text/javascript";
            ifstream file("dashboard" + (path == "/" ? string("/index.html") : path));
            if (!file) throw runtime_error("Start the dashboard from the KernelScope project root");
            data.assign(istreambuf_iterator<char>(file), {});
        } else
            status = "404 Not Found";
    } catch (const exception &e) {
        type = "text/plain";
        status = "400 Bad Request";
        data = e.what();
    }
    auto response =
        "HTTP/1.1 " + status + "\r\nContent-Type: " + type +
        "; charset=utf-8\r\nCache-Control: no-store\r\nX-Content-Type-Options: "
        "nosniff\r\nContent-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; "
        "frame-ancestors 'none'\r\nConnection: close\r\nContent-Length: " +
        to_string(data.size()) + "\r\n\r\n" + data;
    for (size_t sent = 0; sent < response.size();) {
        auto n = send(fd, response.data() + sent, response.size() - sent, 0);
        if (n <= 0) break;
        sent += n;
    }
}

int main(int argc, char **argv)
try {
    int port = argc > 1 ? parseNumber(argv[1]) : 8842;
    if (port < 1024 || port > 65535) throw invalid_argument("Choose port 1024-65535");
    signal(SIGPIPE, SIG_IGN);
    int server = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (::bind(server, (sockaddr *)&addr, sizeof(addr)) || listen(server, 12))
        throw runtime_error("Cannot listen. Try ./build/dashboard 8843");
    cout << "KernelScope   http://127.0.0.1:" << port << "   Ctrl+C to stop" << endl;
    while (true) {
        int fd = accept(server, nullptr, nullptr);
        if (fd < 0) continue;
        serve(fd, port);
        close(fd);
    }
} catch (const exception &e) {
    cerr << e.what() << '\n';
    return 1;
}
