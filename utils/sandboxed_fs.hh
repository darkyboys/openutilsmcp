#pragma once

#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace sandboxed_fs {

namespace fs = std::filesystem;

struct UniqueFd {
    int fd{-1};
    explicit UniqueFd(int f = -1) noexcept : fd(f) {}
    ~UniqueFd() { reset(); }
    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;
    UniqueFd(UniqueFd&& o) noexcept : fd(o.fd) { o.fd = -1; }
    UniqueFd& operator=(UniqueFd&& o) noexcept {
        if (this != &o) { reset(); fd = o.fd; o.fd = -1; }
        return *this;
    }
    void reset(int f = -1) noexcept {
        if (fd >= 0) ::close(fd);
        fd = f;
    }
};

struct EntryInfo {
    std::string rel_path;     // e.g. "img/img.png" (safe to pass back as access_path)
    std::string display_path; // e.g. "/sandbox/img/img.png" (for UI/logs only)
    bool is_dir{false};
    std::uint64_t size{0};
};

namespace detail {

inline fs::path expand_tilde(std::string_view raw) {
    if (raw.empty() || raw[0] != '~') {
        return fs::path(raw);
    }
    if (raw.size() > 1 && raw[1] != '/') {
        return fs::path(raw);
    }
    const char* home = std::getenv("HOME");
    if (!home || *home == '\0') {
        if (const passwd* pw = ::getpwuid(::getuid())) {
            home = pw->pw_dir;
        }
    }
    if (!home || *home == '\0') {
        return fs::path(raw);
    }
    fs::path base(home);
    if (raw.size() == 1) return base;
    return base / raw.substr(2);
}

inline std::vector<std::string> clamp_components(std::string_view access_path) {
    std::vector<std::string> parts;
    for (const auto& p : fs::path(access_path)) {
        std::string s = p.generic_string();
        if (s.empty() || s == "." || s == "/") continue;
        if (s == "..") {
            if (!parts.empty()) parts.pop_back();
            continue;
        }
        parts.push_back(std::move(s));
    }
    return parts;
}

inline std::string join_rel(const std::vector<std::string>& parts) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out.push_back('/');
        out += parts[i];
    }
    return out;
}

inline int openat_confined(
    int dir_fd,
    const char* rel_path,
    int flags,
    mode_t mode = 0,
    __u64 extra_resolve = 0
) {
    open_how how{};
    how.flags = static_cast<__u64>(flags) | O_CLOEXEC;
    how.mode = mode;
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS | extra_resolve;

    int fd = static_cast<int>(::syscall(SYS_openat2, dir_fd, rel_path, &how, sizeof(how)));
    if (fd >= 0) return fd;

    if (errno == ENOSYS || errno == EPERM || errno == EINVAL) {
        int fallback_flags = flags | O_CLOEXEC | O_NOFOLLOW;
        std::string_view sv(rel_path);
        if (sv.find("..") != std::string_view::npos) {
            errno = EXDEV;
            return -1;
        }
        if ((flags & O_CREAT) != 0) {
            return ::openat(dir_fd, rel_path, fallback_flags, mode);
        }
        return ::openat(dir_fd, rel_path, fallback_flags);
    }
    return -1;
}

inline fs::path canonical_root(std::string_view sandbox_root) {
    return fs::canonical(expand_tilde(sandbox_root));
}

inline UniqueFd open_root_fd(const fs::path& canonical_root) {
    UniqueFd fd(::open(canonical_root.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (fd.fd < 0) {
        throw std::system_error(errno, std::generic_category(), "open sandbox root");
    }
    return fd;
}

inline UniqueFd ensure_parent_dir_fd(int root_fd, const std::vector<std::string>& parts, bool create_missing) {
    int cur = ::dup(root_fd);
    if (cur < 0) {
        throw std::system_error(errno, std::generic_category(), "dup root_fd");
    }
    UniqueFd cur_fd(cur);

    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        const std::string& seg = parts[i];
        int next = openat_confined(cur_fd.fd, seg.c_str(), O_PATH | O_DIRECTORY | O_NOFOLLOW);
        if (next < 0 && errno == ENOENT && create_missing) {
            if (::mkdirat(cur_fd.fd, seg.c_str(), 0755) < 0 && errno != EEXIST) {
                throw std::system_error(errno, std::generic_category(), "mkdirat");
            }
            next = openat_confined(cur_fd.fd, seg.c_str(), O_PATH | O_DIRECTORY | O_NOFOLLOW);
        }
        if (next < 0) {
            throw std::system_error(errno, std::generic_category(), "open subdir");
        }
        cur_fd.reset(next);
    }
    return cur_fd;
}

inline void remove_dir_fd_contents(int dir_fd) {
    int dup_fd = ::dup(dir_fd);
    if (dup_fd < 0) {
        throw std::system_error(errno, std::generic_category(), "dup dir_fd");
    }
    DIR* dir = ::fdopendir(dup_fd);
    if (!dir) {
        ::close(dup_fd);
        throw std::system_error(errno, std::generic_category(), "fdopendir");
    }

    struct dirent* ent;
    while ((ent = ::readdir(dir)) != nullptr) {
        std::string_view name(ent->d_name);
        if (name == "." || name == "..") continue;

        struct stat st{};
        if (::fstatat(dir_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) < 0) {
            int saved = errno;
            ::closedir(dir);
            throw std::system_error(saved, std::generic_category(), "fstatat");
        }

        if (S_ISDIR(st.st_mode)) {
            int sub_fd = openat_confined(dir_fd, ent->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            if (sub_fd < 0) {
                int saved = errno;
                ::closedir(dir);
                throw std::system_error(saved, std::generic_category(), "open subdir for delete");
            }
            try {
                UniqueFd sub(sub_fd);
                remove_dir_fd_contents(sub.fd);
            } catch (...) {
                ::closedir(dir);
                throw;
            }
            if (::unlinkat(dir_fd, ent->d_name, AT_REMOVEDIR) < 0) {
                int saved = errno;
                ::closedir(dir);
                throw std::system_error(saved, std::generic_category(), "unlinkat dir");
            }
        } else {
            if (::unlinkat(dir_fd, ent->d_name, 0) < 0) {
                int saved = errno;
                ::closedir(dir);
                throw std::system_error(saved, std::generic_category(), "unlinkat entry");
            }
        }
    }

    ::closedir(dir);
}

} // namespace detail

inline std::string mkdir_sandboxed(std::string_view sandbox_root, std::string_view access_path) {
    fs::path root = detail::canonical_root(sandbox_root);
    auto parts = detail::clamp_components(access_path);
    if (parts.empty()) {
        return root.string();
    }

    UniqueFd root_fd = detail::open_root_fd(root);
    std::vector<std::string> with_leaf = parts;
    with_leaf.push_back("__leaf__");
    detail::ensure_parent_dir_fd(root_fd.fd, with_leaf, /*create_missing=*/true);

    std::string rel = detail::join_rel(parts);
    return (root / rel).lexically_normal().string();
}

inline std::string read_file_sandboxed(
    std::string_view sandbox_root,
    std::string_view access_path,
    std::size_t max_bytes = 16 * 1024 * 1024
) {
    fs::path root = detail::canonical_root(sandbox_root);
    auto parts = detail::clamp_components(access_path);
    if (parts.empty()) {
        throw std::runtime_error("Path points to sandbox root, not a file");
    }

    UniqueFd root_fd = detail::open_root_fd(root);
    std::string rel = detail::join_rel(parts);

    UniqueFd file_fd(detail::openat_confined(root_fd.fd, rel.c_str(), O_RDONLY | O_NOFOLLOW));
    if (file_fd.fd < 0) {
        throw std::system_error(errno, std::generic_category(), "openat read");
    }

    struct stat st{};
    if (::fstat(file_fd.fd, &st) < 0) {
        throw std::system_error(errno, std::generic_category(), "fstat");
    }
    if (!S_ISREG(st.st_mode)) {
        throw std::runtime_error("Target is not a regular file");
    }
    if (st.st_size > 0 && static_cast<std::size_t>(st.st_size) > max_bytes) {
        throw std::runtime_error("File exceeds max_bytes limit");
    }

    std::string buf;
    buf.reserve(st.st_size > 0 ? static_cast<std::size_t>(st.st_size) : 4096);

    while (true) {
        char chunk[64 * 1024];
        ssize_t n = ::read(file_fd.fd, chunk, sizeof(chunk));
        if (n < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "read");
        }
        if (n == 0) break;
        if (buf.size() + static_cast<std::size_t>(n) > max_bytes) {
            throw std::runtime_error("File exceeds max_bytes limit while reading");
        }
        buf.append(chunk, static_cast<std::size_t>(n));
    }
    return buf;
}

inline std::string write_file_sandboxed(
    std::string_view sandbox_root,
    std::string_view access_path,
    std::string_view data,
    bool create_dirs = true,
    bool overwrite = true
) {
    fs::path root = detail::canonical_root(sandbox_root);
    auto parts = detail::clamp_components(access_path);
    if (parts.empty()) {
        throw std::runtime_error("Path points to sandbox root, not a file");
    }

    UniqueFd root_fd = detail::open_root_fd(root);
    UniqueFd parent_fd = detail::ensure_parent_dir_fd(root_fd.fd, parts, create_dirs);
    const std::string& filename = parts.back();

    std::string parent_proc = "/proc/self/fd/" + std::to_string(parent_fd.fd);
    UniqueFd parent_io_fd(::open(parent_proc.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (parent_io_fd.fd < 0) {
        throw std::system_error(errno, std::generic_category(), "open parent_io_fd");
    }

    auto write_all = [&](int fd) {
        std::size_t total = 0;
        while (total < data.size()) {
            ssize_t n = ::write(fd, data.data() + total, data.size() - total);
            if (n < 0) {
                if (errno == EINTR) continue;
                throw std::system_error(errno, std::generic_category(), "write");
            }
            total += static_cast<std::size_t>(n);
        }
        ::fsync(fd);
    };

#ifdef O_TMPFILE
    UniqueFd tmp_fd(::openat(parent_io_fd.fd, ".", O_TMPFILE | O_WRONLY | O_CLOEXEC, 0644));
    if (tmp_fd.fd >= 0) {
        write_all(tmp_fd.fd);
        std::string tmp_proc = "/proc/self/fd/" + std::to_string(tmp_fd.fd);

        if (!overwrite) {
            if (::linkat(AT_FDCWD, tmp_proc.c_str(), parent_io_fd.fd, filename.c_str(), AT_SYMLINK_FOLLOW) < 0) {
                throw std::system_error(errno, std::generic_category(), "linkat create-only");
            }
        } else {
            std::string staged = ".mcp_tmp_" + std::to_string(::getpid()) + "_" + filename;
            if (::linkat(AT_FDCWD, tmp_proc.c_str(), parent_io_fd.fd, staged.c_str(), AT_SYMLINK_FOLLOW) < 0) {
                throw std::system_error(errno, std::generic_category(), "linkat staged");
            }
            if (::renameat(parent_io_fd.fd, staged.c_str(), parent_io_fd.fd, filename.c_str()) < 0) {
                ::unlinkat(parent_io_fd.fd, staged.c_str(), 0);
                throw std::system_error(errno, std::generic_category(), "renameat");
            }
        }
        return (root / detail::join_rel(parts)).lexically_normal().string();
    }
#endif

    int flags = O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | (overwrite ? O_TRUNC : O_EXCL);
    UniqueFd out_fd(::openat(parent_io_fd.fd, filename.c_str(), flags, 0644));
    if (out_fd.fd < 0) {
        throw std::system_error(errno, std::generic_category(), "openat fallback write");
    }
    write_all(out_fd.fd);
    return (root / detail::join_rel(parts)).lexically_normal().string();
}

inline std::string remove_file_sandboxed(
    std::string_view sandbox_root,
    std::string_view access_path
) {
    fs::path root = detail::canonical_root(sandbox_root);
    auto parts = detail::clamp_components(access_path);
    if (parts.empty()) {
        throw std::runtime_error("Path points to sandbox root, not a file");
    }

    UniqueFd root_fd = detail::open_root_fd(root);
    UniqueFd parent_fd = detail::ensure_parent_dir_fd(root_fd.fd, parts, /*create_missing=*/false);
    const std::string& filename = parts.back();

    struct stat st{};
    if (::fstatat(parent_fd.fd, filename.c_str(), &st, AT_SYMLINK_NOFOLLOW) < 0) {
        throw std::system_error(errno, std::generic_category(), "fstatat file");
    }
    if (S_ISDIR(st.st_mode)) {
        throw std::runtime_error("Target is a directory; use remove_dir_sandboxed");
    }
    if (::unlinkat(parent_fd.fd, filename.c_str(), 0) < 0) {
        throw std::system_error(errno, std::generic_category(), "unlinkat file");
    }

    return detail::join_rel(parts);
}

inline std::string remove_dir_sandboxed(
    std::string_view sandbox_root,
    std::string_view access_path,
    bool recursive = false
) {
    fs::path root = detail::canonical_root(sandbox_root);
    auto parts = detail::clamp_components(access_path);
    if (parts.empty()) {
        throw std::runtime_error("Refusing to remove sandbox root");
    }

    UniqueFd root_fd = detail::open_root_fd(root);
    UniqueFd parent_fd = detail::ensure_parent_dir_fd(root_fd.fd, parts, /*create_missing=*/false);
    const std::string& dirname = parts.back();

    if (recursive) {
        UniqueFd target_fd(detail::openat_confined(
            parent_fd.fd, dirname.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW
        ));
        if (target_fd.fd < 0) {
            throw std::system_error(errno, std::generic_category(), "open dir for recursive delete");
        }
        detail::remove_dir_fd_contents(target_fd.fd);
    }

    if (::unlinkat(parent_fd.fd, dirname.c_str(), AT_REMOVEDIR) < 0) {
        throw std::system_error(errno, std::generic_category(), "unlinkat AT_REMOVEDIR");
    }

    return detail::join_rel(parts);
}

inline std::vector<EntryInfo> list_sandboxed(
    std::string_view sandbox_root,
    std::string_view access_path = "",
    bool recursive = true,
    bool files_only = false
) {
    fs::path root = detail::canonical_root(sandbox_root);
    auto start_parts = detail::clamp_components(access_path);
    UniqueFd root_fd = detail::open_root_fd(root);

    std::vector<EntryInfo> results;

    auto walk = [&](auto& self, int dir_fd, const std::vector<std::string>& rel_parts) -> void {
        int dup_fd = ::dup(dir_fd);
        if (dup_fd < 0) return;
        DIR* dir = ::fdopendir(dup_fd);
        if (!dir) {
            ::close(dup_fd);
            return;
        }

        struct dirent* ent;
        while ((ent = ::readdir(dir)) != nullptr) {
            std::string_view name(ent->d_name);
            if (name == "." || name == "..") continue;

            struct stat st{};
            if (::fstatat(dir_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) < 0) continue;
            if (S_ISLNK(st.st_mode)) continue;

            std::vector<std::string> next_parts = rel_parts;
            next_parts.emplace_back(name);
            std::string rel_str = detail::join_rel(next_parts);

            bool is_dir = S_ISDIR(st.st_mode);
            bool is_reg = S_ISREG(st.st_mode);
            if (!is_dir && !is_reg) continue;

            if (!files_only || is_reg) {
                results.push_back(EntryInfo{
                    rel_str,
                    (root / rel_str).lexically_normal().string(),
                    is_dir,
                    is_reg ? static_cast<std::uint64_t>(st.st_size) : 0ULL
                });
            }

            if (is_dir && recursive) {
                int sub_fd = detail::openat_confined(dir_fd, ent->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
                if (sub_fd >= 0) {
                    UniqueFd sub(sub_fd);
                    self(self, sub.fd, next_parts);
                }
            }
        }
        ::closedir(dir);
    };

    if (start_parts.empty()) {
        UniqueFd start_fd(::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (start_fd.fd < 0) {
            throw std::system_error(errno, std::generic_category(), "open start dir");
        }
        walk(walk, start_fd.fd, {});
    } else {
        std::string rel = detail::join_rel(start_parts);
        UniqueFd start_fd(detail::openat_confined(root_fd.fd, rel.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
        if (start_fd.fd < 0) {
            throw std::system_error(errno, std::generic_category(), "open start subdir");
        }
        walk(walk, start_fd.fd, start_parts);
    }

    return results;
}

} // namespace sandboxed_fs