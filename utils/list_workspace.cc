#include "sandboxed_fs.hh"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <pwd.h>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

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
    bool recursive = false;
    std::string subpath;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "-d") {
            std::cout
                << "list_workspace lists files and folders inside the workspace sandbox using relative paths. "
                << "Usage: list_workspace [-a|--all|-e] [subpath] | -d. "
                << "Output format: type=<file|folder> size=<bytes|-> path=<relative_path>\n";
            return 0;
        }
        if (arg == "-a" || arg == "--all" || arg == "-e") {
            recursive = true;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            std::cerr << "Error: Unknown flag '" << arg << "'. Use -d for usage.\n";
            return 1;
        }
        if (!subpath.empty()) {
            std::cerr << "Error: Expected at most one subpath argument.\n";
            return 1;
        }
        subpath = std::string(arg);
    }

    try {
        fs::path workspace_root = expand_workspace_root();
        fs::create_directories(workspace_root);

        std::vector<sandboxed_fs::EntryInfo> entries = sandboxed_fs::list_sandboxed(
            workspace_root.string(),
            subpath,
            recursive,
            /*files_only=*/false
        );

        for (const auto& entry : entries) {
            if (entry.is_dir) {
                std::cout << "type=folder size=- path=" << entry.rel_path << '\n';
            } else {
                std::cout << "type=file size=" << entry.size << "B path=" << entry.rel_path << '\n';
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "list_workspace failed: " << e.what() << '\n';
        return 2;
    }
}