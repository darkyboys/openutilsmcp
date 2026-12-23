#include "sandboxed_fs.hh"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <pwd.h>
#include <string>
#include <string_view>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

fs::path expand_workspace_root() {
    const char* home = std::getenv("HOME");
    if (!home || *home == '\0') {
        if (const passwd* pw = ::getpwuid(::getuid())) {
            home = pw->pw_dir;
        }
    }
    fs::path base = (home && *home != '\0') ? fs::path(home) : fs::current_path();
    return base / ".local/share/openutilsmcp/workspace";
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 2) {
        std::cerr << "Error: Accept only one argument (-d for description) or none.\n";
        return 1;
    }

    if (argc == 2) {
        std::string_view arg(argv[1]);
        if (arg == "-d") {
            std::cout
                << "clean_workspace completely removes all files and folders inside the workspace sandbox. "
                << "Warning: deleted data cannot be recovered.\n";
            return 0;
        }
        std::cerr << "Error: Unknown argument.\n";
        return 1;
    }

    try {
        fs::path workspace_root = expand_workspace_root();
        fs::create_directories(workspace_root);

        fs::path canon_root = sandboxed_fs::detail::canonical_root(workspace_root.string());
        sandboxed_fs::UniqueFd root_fd = sandboxed_fs::detail::open_root_fd(canon_root);

        // Open a real directory fd (not O_PATH) for fdopendir/unlinkat traversal inside the sandbox.
        int dir_fd = sandboxed_fs::detail::openat_confined(
            root_fd.fd,
            ".",
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW
        );
        if (dir_fd < 0) {
            dir_fd = ::open(canon_root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        }
        if (dir_fd < 0) {
            throw std::system_error(errno, std::generic_category(), "open workspace root for cleanup");
        }

        sandboxed_fs::UniqueFd root_dir_fd(dir_fd);
        sandboxed_fs::detail::remove_dir_fd_contents(root_dir_fd.fd);

        std::cout << "Cleaned workspace.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "clean_workspace failed: " << e.what() << '\n';
        return 2;
    }
}
