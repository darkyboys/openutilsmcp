#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

namespace tiny_http {

struct Request {
    std::string method;
    std::string path;
    std::unordered_map<std::string, std::string> headers; // lower-cased keys
    std::string body;

    bool has_header(const std::string& key) const {
        return headers.find(to_lower(key)) != headers.end();
    }

    std::string get_header_value(const std::string& key) const {
        auto it = headers.find(to_lower(key));
        return (it == headers.end()) ? std::string{} : it->second;
    }

    static std::string to_lower(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }
};

struct Response {
    int status = 200;
    std::string content_type = "text/plain; charset=utf-8";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;

    void set_header(const std::string& k, const std::string& v) {
        for (auto& kv : headers) {
            if (Request::to_lower(kv.first) == Request::to_lower(k)) {
                kv.second = v;
                return;
            }
        }
        headers.emplace_back(k, v);
    }

    void set_content(std::string data, std::string mime) {
        body = std::move(data);
        content_type = std::move(mime);
    }
};

using Handler = std::function<void(const Request&, Response&)>;

class Server {
public:
    Server() {
        ::signal(SIGPIPE, SIG_IGN);
    }

    ~Server() {
        stop();
    }

    void Options(const std::string& pattern, Handler h) {
        add_route("OPTIONS", pattern, std::move(h));
    }

    void Get(const std::string& pattern, Handler h) {
        add_route("GET", pattern, std::move(h));
    }

    void Post(const std::string& pattern, Handler h) {
        add_route("POST", pattern, std::move(h));
    }

    bool listen(const std::string& host, int port) {
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return false;

        int opt = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<uint16_t>(port));
        if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
            ::close(fd);
            return false;
        }

        if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            ::close(fd);
            return false;
        }

        if (::listen(fd, 64) < 0) {
            ::close(fd);
            return false;
        }

        listen_fd_.store(fd);
        running_.store(true);

        while (running_.load()) {
            int client_fd = ::accept(fd, nullptr, nullptr);
            if (client_fd < 0) {
                if (!running_.load()) break;
                if (errno == EINTR) continue;
                break;
            }
            std::thread(&Server::handle_client, this, client_fd).detach();
        }

        stop();
        return true;
    }

    void stop() {
        running_.store(false);
        int fd = listen_fd_.exchange(-1);
        if (fd >= 0) {
            ::shutdown(fd, SHUT_RDWR);
            ::close(fd);
        }
    }

private:
    struct Route {
        std::string method;
        std::string pattern;
        Handler handler;
    };

    std::vector<Route> routes_;
    std::atomic<int> listen_fd_{-1};
    std::atomic<bool> running_{false};

    void add_route(const std::string& method, const std::string& pattern, Handler h) {
        routes_.push_back(Route{method, pattern, std::move(h)});
    }

    static std::string trim(std::string s) {
        size_t a = 0;
        while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
        size_t b = s.size();
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
        return s.substr(a, b - a);
    }

    static bool read_line(int fd, std::string& buf, std::string& line, size_t max_len = 16384) {
        while (true) {
            auto pos = buf.find("\r\n");
            if (pos != std::string::npos) {
                line = buf.substr(0, pos);
                buf.erase(0, pos + 2);
                return true;
            }
            if (buf.size() > max_len) return false;
            char tmp[4096];
            ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
            if (n <= 0) return false;
            buf.append(tmp, static_cast<size_t>(n));
        }
    }

    static bool read_exact(int fd, std::string& buf, size_t target, std::string& out, size_t max_body = 16 * 1024 * 1024) {
        if (target > max_body) return false;
        out.clear();
        out.reserve(target);
        size_t take = std::min(buf.size(), target);
        out.append(buf, 0, take);
        buf.erase(0, take);

        while (out.size() < target) {
            char tmp[8192];
            size_t want = std::min(sizeof(tmp), target - out.size());
            ssize_t n = ::recv(fd, tmp, want, 0);
            if (n <= 0) return false;
            out.append(tmp, static_cast<size_t>(n));
        }
        return true;
    }

    static bool read_chunked(int fd, std::string& buf, std::string& out, size_t max_body = 16 * 1024 * 1024) {
        out.clear();
        while (true) {
            std::string size_line;
            if (!read_line(fd, buf, size_line, 256)) return false;
            auto semi = size_line.find(';');
            if (semi != std::string::npos) size_line.erase(semi);
            size_line = trim(size_line);

            char* end = nullptr;
            unsigned long chunk_sz = std::strtoul(size_line.c_str(), &end, 16);
            if (end == size_line.c_str()) return false;
            if (chunk_sz == 0) {
                std::string trailer;
                while (read_line(fd, buf, trailer, 4096)) {
                    if (trailer.empty()) break;
                }
                return true;
            }
            if (out.size() + chunk_sz > max_body) return false;

            std::string chunk;
            if (!read_exact(fd, buf, chunk_sz, chunk, max_body)) return false;
            out.append(chunk);

            std::string crlf;
            if (!read_line(fd, buf, crlf, 16)) return false;
        }
    }

    static const char* status_text(int code) {
        switch (code) {
            case 200: return "OK";
            case 202: return "Accepted";
            case 204: return "No Content";
            case 400: return "Bad Request";
            case 404: return "Not Found";
            case 405: return "Method Not Allowed";
            case 500: return "Internal Server Error";
            default:  return "OK";
        }
    }

    static bool send_all(int fd, const std::string& data) {
        size_t sent = 0;
        while (sent < data.size()) {
            ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
            if (n <= 0) {
                if (errno == EINTR) continue;
                return false;
            }
            sent += static_cast<size_t>(n);
        }
        return true;
    }

    bool match_route(const std::string& method, const std::string& path, Handler& out) const {
        for (const auto& r : routes_) {
            if (r.method != method) continue;
            if (r.pattern == path || r.pattern == ".*" || r.pattern == R"(.*)") {
                out = r.handler;
                return true;
            }
        }
        return false;
    }

    void handle_client(int fd) {
        std::string buf;
        std::string req_line;
        if (!read_line(fd, buf, req_line)) {
            ::close(fd);
            return;
        }

        Request req;
        size_t sp1 = req_line.find(' ');
        size_t sp2 = (sp1 == std::string::npos) ? std::string::npos : req_line.find(' ', sp1 + 1);
        if (sp1 == std::string::npos || sp2 == std::string::npos) {
            ::close(fd);
            return;
        }
        req.method = req_line.substr(0, sp1);
        std::string raw_target = req_line.substr(sp1 + 1, sp2 - (sp1 + 1));
        auto qpos = raw_target.find('?');
        req.path = (qpos == std::string::npos) ? raw_target : raw_target.substr(0, qpos);

        std::string hdr_line;
        while (read_line(fd, buf, hdr_line)) {
            if (hdr_line.empty()) break;
            auto colon = hdr_line.find(':');
            if (colon == std::string::npos) continue;
            std::string k = Request::to_lower(trim(hdr_line.substr(0, colon)));
            std::string v = trim(hdr_line.substr(colon + 1));
            req.headers[k] = v;
        }

        std::string te = Request::to_lower(req.get_header_value("transfer-encoding"));
        if (te.find("chunked") != std::string::npos) {
            if (!read_chunked(fd, buf, req.body)) {
                ::close(fd);
                return;
            }
        } else if (req.has_header("content-length")) {
            size_t len = static_cast<size_t>(std::strtoull(req.get_header_value("content-length").c_str(), nullptr, 10));
            if (!read_exact(fd, buf, len, req.body)) {
                ::close(fd);
                return;
            }
        }

        Response res;
        Handler h;
        if (match_route(req.method, req.path, h)) {
            h(req, res);
        } else {
            res.status = 404;
            res.set_content("{\"error\":\"not found\"}", "application/json");
        }

        std::string raw;
        raw.reserve(256 + res.body.size());
        raw += "HTTP/1.1 " + std::to_string(res.status) + " " + status_text(res.status) + "\r\n";
        raw += "Content-Type: " + res.content_type + "\r\n";
        raw += "Content-Length: " + std::to_string(res.body.size()) + "\r\n";
        raw += "Connection: close\r\n";
        for (const auto& kv : res.headers) {
            raw += kv.first + ": " + kv.second + "\r\n";
        }
        raw += "\r\n";
        raw += res.body;

        send_all(fd, raw);
        ::close(fd);
    }
};

} // namespace tiny_http