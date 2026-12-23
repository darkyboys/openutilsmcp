#include "sandboxed_fs.hh"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <pwd.h>
#include <string>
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
            << "write_file writes content to a file inside the workspace sandbox. "
            << "Usage: write_file <path> <content>. "
            << "Example: write_file a.txt \"Hello world\"\n";
        return 0;
    }

    if (argc != 3) {
        std::cerr
            << "Error: Expected 2 arguments (<path> <content>) or -d. "
            << "Example: write_file a.txt \"Hello world\"\n";
        return 1;
    }

    std::string rel_path = argv[1];
    std::string data = argv[2];

    try {
        fs::path workspace_root = expand_workspace_root();
        fs::create_directories(workspace_root);

        std::string written_path = sandboxed_fs::write_file_sandboxed(
            workspace_root.string(),
            rel_path,
            data,
            /*create_dirs=*/true,
            /*overwrite=*/true
        );

        std::cout << "Written the file "<< rel_path << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "write_file failed: " << e.what() << '\n';
        return 2;
    }
}