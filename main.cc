// OpenUtilsMCP - Public Domain (Unlicense / CC0)
// MCP server over tiny_http.hh exposing each executable in
// ~/.local/share/openutilsmcp/utils (with `-d` support) as its own MCP tool,
// passing `arguments.args` directly as argv and capturing stdout via pipes.

#include "tiny_http.hh"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

struct ToolCallRequest {
    std::string name;
    std::vector<std::string> args;
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    bool parse_string(std::string& out) {
        skip_ws();
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char e = src_[pos_++];
                switch (e) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return false;
                        unsigned int cp = std::stoul(src_.substr(pos_, 4), nullptr, 16);
                        pos_ += 4;
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_string_array(std::vector<std::string>& out) {
        skip_ws();
        if (pos_ >= src_.size() || src_[pos_] != '[') return false;
        ++pos_;
        out.clear();
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            std::string item;
            if (!parse_string(item)) return false;
            out.push_back(std::move(item));
            skip_ws();
            if (pos_ >= src_.size()) return false;
            if (src_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (src_[pos_] != ',') return false;
            ++pos_;
        }
    }

    std::optional<std::string> get_string_field(const std::string& key) {
        size_t p = find_key(key);
        if (p == std::string::npos) return std::nullopt;
        pos_ = p;
        std::string val;
        if (!parse_string(val)) return std::nullopt;
        return val;
    }

    std::optional<std::string> get_raw_id() {
        size_t p = find_key("id");
        if (p == std::string::npos) return std::nullopt;
        pos_ = p;
        skip_ws();
        if (pos_ >= src_.size()) return std::nullopt;
        size_t start = pos_;
        if (src_[pos_] == '"') {
            std::string tmp;
            if (!parse_string(tmp)) return std::nullopt;
            return src_.substr(start, pos_ - start);
        }
        while (pos_ < src_.size() &&
               (std::isalnum(static_cast<unsigned char>(src_[pos_])) ||
                src_[pos_] == '-' || src_[pos_] == '.')) {
            ++pos_;
        }
        if (pos_ == start) return std::nullopt;
        return src_.substr(start, pos_ - start);
    }

    std::optional<ToolCallRequest> get_tool_call() {
        size_t params_pos = find_key("params");
        if (params_pos == std::string::npos) return std::nullopt;
        pos_ = params_pos;
        skip_ws();
        if (pos_ >= src_.size() || src_[pos_] != '{') return std::nullopt;

        std::string params_obj = extract_object_slice(pos_);
        if (params_obj.empty()) return std::nullopt;

        JsonParser pp(params_obj);
        auto name = pp.get_string_field("name");
        if (!name || name->empty()) return std::nullopt;

        ToolCallRequest req;
        req.name = *name;

        size_t args_pos = pp.find_key("arguments");
        if (args_pos != std::string::npos) {
            pp.pos_ = args_pos;
            pp.skip_ws();
            if (pp.pos_ < params_obj.size() && params_obj[pp.pos_] == '{') {
                std::string args_obj = pp.extract_object_slice(pp.pos_);
                JsonParser ap(args_obj);

                size_t arr_pos = ap.find_key("args");
                if (arr_pos != std::string::npos) {
                    ap.pos_ = arr_pos;
                    ap.parse_string_array(req.args);
                }
            }
        }
        return req;
    }

private:
    const std::string& src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    std::string extract_object_slice(size_t start) const {
        int depth = 0;
        bool in_str = false;
        bool esc = false;
        for (size_t i = start; i < src_.size(); ++i) {
            char c = src_[i];
            if (in_str) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') in_str = false;
            } else {
                if (c == '"') in_str = true;
                else if (c == '{') ++depth;
                else if (c == '}') {
                    if (--depth == 0) return src_.substr(start, i - start + 1);
                }
            }
        }
        return {};
    }

    size_t find_key(const std::string& key) const {
        int depth = 0;
        bool in_str = false;
        bool esc = false;
        for (size_t i = 0; i < src_.size(); ++i) {
            char c = src_[i];
            if (in_str) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') in_str = false;
            } else {
                if (c == '"') {
                    if (depth == 1) {
                        size_t end_q = src_.find('"', i + 1);
                        if (end_q != std::string::npos &&
                            src_.substr(i + 1, end_q - (i + 1)) == key) {
                            size_t colon = end_q + 1;
                            while (colon < src_.size() &&
                                   std::isspace(static_cast<unsigned char>(src_[colon]))) {
                                ++colon;
                            }
                            if (colon < src_.size() && src_[colon] == ':') {
                                return colon + 1;
                            }
                        }
                    }
                    in_str = true;
                } else if (c == '{') {
                    ++depth;
                } else if (c == '}') {
                    --depth;
                }
            }
        }
        return std::string::npos;
    }
};

struct UtilSpec {
    std::string name;
    std::string description;
    fs::path path;
};

struct ExecResult {
    int exit_code = -1;
    bool timed_out = false;
    std::string stdout_data;
    std::string stderr_data;
};

bool is_safe_util_name(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    for (unsigned char c : name) {
        if (!(std::isalnum(c) || c == '_' || c == '-')) return false;
    }
    return true;
}

fs::path utils_dir() {
    const char* xdg_data = std::getenv("XDG_DATA_HOME");
    if (xdg_data && *xdg_data) {
        return fs::path(xdg_data) / "openutilsmcp" / "utils";
    }
    const char* home = std::getenv("HOME");
    if (!home || !*home) return {};
    return fs::path(home) / ".local" / "share" / "openutilsmcp" / "utils";
}

ExecResult run_util_argv(const fs::path& path,
                         const std::vector<std::string>& args,
                         int timeout_ms = 15000) {
    ExecResult res;
    int out_pipe[2]{-1, -1};
    int err_pipe[2]{-1, -1};

    if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
        res.stderr_data = "pipe() failed";
        return res;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);
        res.stderr_data = "fork() failed";
        return res;
    }

    if (pid == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);

        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);

        std::vector<std::string> arg_storage;
        arg_storage.reserve(args.size() + 1);
        arg_storage.push_back(path.string());
        for (const auto& a : args) {
            arg_storage.push_back(a);
        }

        std::vector<char*> argv;
        argv.reserve(arg_storage.size() + 1);
        for (auto& s : arg_storage) {
            argv.push_back(s.data());
        }
        argv.push_back(nullptr);

        execv(path.c_str(), argv.data());
        _exit(127);
    }

    close(out_pipe[1]);
    close(err_pipe[1]);

    fcntl(out_pipe[0], F_SETFL, O_NONBLOCK);
    fcntl(err_pipe[0], F_SETFL, O_NONBLOCK);

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    bool out_open = true;
    bool err_open = true;

    while (out_open || err_open) {
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            res.timed_out = true;
            kill(pid, SIGKILL);
            break;
        }
        int rem_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());

        std::array<pollfd, 2> pfds{};
        pfds[0] = {out_open ? out_pipe[0] : -1, POLLIN, 0};
        pfds[1] = {err_open ? err_pipe[0] : -1, POLLIN, 0};

        int pr = poll(pfds.data(), 2, std::min(rem_ms, 200));
        if (pr < 0) break;

        char buf[4096];
        if (out_open && (pfds[0].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t n = read(out_pipe[0], buf, sizeof(buf));
            if (n > 0) res.stdout_data.append(buf, static_cast<size_t>(n));
            else if (n == 0) out_open = false;
        }
        if (err_open && (pfds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t n = read(err_pipe[0], buf, sizeof(buf));
            if (n > 0) res.stderr_data.append(buf, static_cast<size_t>(n));
            else if (n == 0) err_open = false;
        }
    }

    close(out_pipe[0]);
    close(err_pipe[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) res.exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.exit_code = 128 + WTERMSIG(status);
    return res;
}

std::string trim_copy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::unordered_map<std::string, UtilSpec> discover_utils(const fs::path& dir) {
    std::unordered_map<std::string, UtilSpec> tools;
    std::error_code ec;
    if (dir.empty() || !fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return tools;
    }

    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec) && !entry.is_symlink(ec)) continue;

        std::string name = entry.path().filename().string();
        if (!is_safe_util_name(name)) continue;

        auto perms = fs::status(entry.path(), ec).permissions();
        if (ec || (perms & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) == fs::perms::none) {
            continue;
        }

        ExecResult probe = run_util_argv(entry.path(), {"-d"}, 3000);
        if (probe.timed_out || probe.exit_code != 0) continue;

        std::string desc = trim_copy(probe.stdout_data);
        if (desc.empty()) continue;

        tools[name] = UtilSpec{name, desc, entry.path()};
    }
    return tools;
}

std::string json_rpc_result(const std::string& id_raw, const std::string& result_json) {
    return "{\"jsonrpc\":\"2.0\",\"id\":" + id_raw + ",\"result\":" + result_json + "}";
}

std::string json_rpc_error(const std::string& id_raw, int code, const std::string& message) {
    return "{\"jsonrpc\":\"2.0\",\"id\":" + id_raw +
           ",\"error\":{\"code\":" + std::to_string(code) +
           ",\"message\":\"" + json_escape(message) + "\"}}";
}

std::optional<int> parse_port(const std::string& s) {
    if (s.empty()) return std::nullopt;
    char* end = nullptr;
    errno = 0;
    long val = std::strtol(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0') return std::nullopt;
    if (val < 1 || val > 65535) return std::nullopt;
    return static_cast<int>(val);
}

void print_usage(const char* prog) {
    std::cerr << "Usage: " << prog << " [-h|--host HOST] [-p|--port PORT] [HOST [PORT]]\n"
              << "  -h, --host HOST   Bind address (default: 127.0.0.1)\n"
              << "  -p, --port PORT   Listen port 1-65535 (default: 8765)\n";
}

struct CliConfig {
    std::string host = "127.0.0.1";
    int port = 8765;
    bool show_help = false;
    bool ok = true;
};

CliConfig parse_cli(int argc, char** argv) {
    CliConfig cfg;
    std::vector<std::string> positional;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help") {
            cfg.show_help = true;
            return cfg;
        }
        if (arg == "-p" || arg == "--port") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << "\n";
                cfg.ok = false;
                return cfg;
            }
            auto p = parse_port(argv[++i]);
            if (!p) {
                std::cerr << "Invalid port: " << argv[i] << "\n";
                cfg.ok = false;
                return cfg;
            }
            cfg.port = *p;
        } else if (arg.rfind("--port=", 0) == 0) {
            auto p = parse_port(arg.substr(7));
            if (!p) {
                std::cerr << "Invalid port: " << arg << "\n";
                cfg.ok = false;
                return cfg;
            }
            cfg.port = *p;
        } else if (arg == "-h" || arg == "--host") {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << "\n";
                cfg.ok = false;
                return cfg;
            }
            cfg.host = argv[++i];
        } else if (arg.rfind("--host=", 0) == 0) {
            cfg.host = arg.substr(7);
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "Unknown option: " << arg << "\n";
            cfg.ok = false;
            return cfg;
        } else {
            positional.push_back(arg);
        }
    }

    if (positional.size() >= 1) cfg.host = positional[0];
    if (positional.size() >= 2) {
        auto p = parse_port(positional[1]);
        if (!p) {
            std::cerr << "Invalid port: " << positional[1] << "\n";
            cfg.ok = false;
            return cfg;
        }
        cfg.port = *p;
    }
    return cfg;
}

} // namespace

int main(int argc, char** argv) {
    CliConfig cfg = parse_cli(argc, argv);
    if (cfg.show_help) {
        print_usage(argv[0]);
        return 0;
    }
    if (!cfg.ok) {
        print_usage(argv[0]);
        return 1;
    }

    fs::path dir = utils_dir();
    if (!dir.empty()) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }

    tiny_http::Server svr;

    auto apply_cors = [](const tiny_http::Request& req, tiny_http::Response& res) {
        std::string origin = req.has_header("Origin") ? req.get_header_value("Origin") : "*";
        res.set_header("Access-Control-Allow-Origin", origin.empty() ? "*" : origin);
        res.set_header("Vary", "Origin");
        res.set_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");

        std::string req_headers = req.has_header("Access-Control-Request-Headers")
            ? req.get_header_value("Access-Control-Request-Headers")
            : "Content-Type, Accept, Mcp-Session-Id, Last-Event-ID";
        res.set_header("Access-Control-Allow-Headers", req_headers);
        res.set_header("Access-Control-Expose-Headers", "Mcp-Session-Id, Content-Type");

        if (req.has_header("Access-Control-Request-Private-Network")) {
            res.set_header("Access-Control-Allow-Private-Network", "true");
        }
    };

    svr.Options(R"(.*)", [&apply_cors](const tiny_http::Request& req, tiny_http::Response& res) {
        apply_cors(req, res);
        res.status = 204;
    });

    svr.Get("/", [&apply_cors](const tiny_http::Request& req, tiny_http::Response& res) {
        apply_cors(req, res);
        res.set_content("{\"status\":\"ok\",\"server\":\"OpenUtilsMCP\",\"endpoint\":\"/mcp\"}",
                        "application/json");
    });

    svr.Get("/mcp", [&apply_cors](const tiny_http::Request& req, tiny_http::Response& res) {
        apply_cors(req, res);
        res.status = 405;
        res.set_header("Allow", "POST, OPTIONS");
        res.set_content("Use POST for MCP JSON-RPC requests", "text/plain");
    });

    svr.Post("/mcp", [&dir, &apply_cors](const tiny_http::Request& req, tiny_http::Response& res) {
        apply_cors(req, res);

        JsonParser parser(req.body);
        auto method_opt = parser.get_string_field("method");
        auto id_opt = parser.get_raw_id();

        if (!method_opt) {
            res.status = 400;
            res.set_content(json_rpc_error("null", -32600, "Missing method"), "application/json");
            return;
        }

        const std::string& method = *method_opt;
        const std::string id_raw = id_opt.value_or("null");

        if (req.has_header("Mcp-Session-Id")) {
            res.set_header("Mcp-Session-Id", req.get_header_value("Mcp-Session-Id"));
        } else if (method == "initialize") {
            res.set_header("Mcp-Session-Id", "openutilsmcp-session");
        }

        if (method.rfind("notifications/", 0) == 0) {
            res.status = 202;
            return;
        }

        std::string payload;
        if (method == "initialize") {
            payload = json_rpc_result(
                id_raw,
                "{\"protocolVersion\":\"2024-11-05\","
                "\"capabilities\":{\"tools\":{\"listChanged\":false}},"
                "\"serverInfo\":{\"name\":\"OpenUtilsMCP\",\"version\":\"0.9.0\"}}");
        } else if (method == "ping") {
            payload = json_rpc_result(id_raw, "{}");
        } else if (method == "tools/list") {
            auto utils = discover_utils(dir);
            std::ostringstream arr;
            arr << "[";
            bool first = true;
            for (const auto& [name, spec] : utils) {
                if (!first) arr << ",";
                first = false;
                arr << "{"
                    << "\"name\":\"" << json_escape(spec.name) << "\","
                    << "\"description\":\"" << json_escape(spec.description) << "\","
                    << "\"inputSchema\":{"
                    << "\"type\":\"object\","
                    << "\"properties\":{"
                    << "\"args\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":\"CLI arguments passed directly to argv\"}"
                    << "}"
                    << "}}";
            }
            arr << "]";
            payload = json_rpc_result(id_raw, "{\"tools\":" + arr.str() + "}");
        } else if (method == "tools/call") {
            auto call_opt = parser.get_tool_call();
            if (!call_opt) {
                payload = json_rpc_error(id_raw, -32602, "Invalid tools/call params");
            } else {
                auto utils = discover_utils(dir);
                auto it = utils.find(call_opt->name);
                if (it == utils.end()) {
                    payload = json_rpc_error(id_raw, -32601, "Invalid or missing util: " + call_opt->name);
                } else {
                    ExecResult exec = run_util_argv(it->second.path, call_opt->args);
                    bool is_error = exec.timed_out || exec.exit_code != 0;
                    std::string out = exec.stdout_data;
                    if (exec.timed_out) out += (out.empty() ? "" : "\n") + std::string("[timed out]");
                    if (!exec.stderr_data.empty()) out += (out.empty() ? "" : "\n[stderr]\n") + exec.stderr_data;
                    payload = json_rpc_result(
                        id_raw,
                        "{\"content\":[{\"type\":\"text\",\"text\":\"" + json_escape(out) + "\"}],"
                        "\"isError\":" + (is_error ? "true" : "false") + "}");
                }
            }
        } else {
            payload = json_rpc_error(id_raw, -32601, "Method not found: " + method);
        }

        res.set_content(payload, "application/json");
    });

    std::cout << "OpenUtilsMCP listening on http://" << cfg.host << ":" << cfg.port << "/mcp\n";
    svr.listen(cfg.host, cfg.port);
    return 0;
}