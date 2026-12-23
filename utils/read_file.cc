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
    if (argc == 2 && std::string_view(argv[1]) == "-d") {
        std::cout
            << "read_file allows you to read any file from the workspace sandbox. "
            << "Usage: read_file <path> | -d. Example: read_file a.txt\n";
        return 0;
    }

    if (argc != 2) {
        std::cerr
            << "Error: Accept only one argument (<path> or -d).\n";
        return 1;
    }

    std::string_view rel_path = argv[1];

    try {
        fs::path workspace_root = expand_workspace_root();
        fs::create_directories(workspace_root);

        std::string content = sandboxed_fs::read_file_sandboxed(
            workspace_root.string(),
            rel_path
        );
        std::cout << content << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "read_file failed: " << e.what() << '\n';
        return 2;
    }
}