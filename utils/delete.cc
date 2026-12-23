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
            << "delete removes a file or folder inside the workspace sandbox. "
            << "Usage: delete file <path> | delete folder [-r|--recursive|--no-recursive] <path> | -d\n";
        return 0;
    }

    if (argc < 3) {
        std::cerr << "Error: Usage: delete file <path> | delete folder [-r|--recursive|--no-recursive] <path> | -d\n";
        return 1;
    }

    std::string_view kind = argv[1];
    bool is_folder = (kind == "folder" || kind == "dir" || kind == "directory");
    bool is_file = (kind == "file");

    if (!is_folder && !is_file) {
        std::cerr << "Error: Unknown type '" << kind << "'. Expected 'file' or 'folder'.\n";
        return 1;
    }

    bool recursive = is_folder; // Folders delete recursively by default for MCP ergonomics.
    bool explicit_recursive_flag = false;
    std::string target;

    for (int i = 2; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "-r" || arg == "--recursive") {
            recursive = true;
            explicit_recursive_flag = true;
            continue;
        }
        if (arg == "--no-recursive") {
            recursive = false;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            std::cerr << "Error: Unknown flag '" << arg << "'.\n";
            return 1;
        }
        if (!target.empty()) {
            std::cerr << "Error: Expected a single <path>.\n";
            return 1;
        }
        target = std::string(arg);
    }

    if (target.empty()) {
        std::cerr << "Error: Missing <path>.\n";
        return 1;
    }

    try {
        fs::path root = expand_workspace_root();
        fs::create_directories(root);

        if (is_file) {
            if (explicit_recursive_flag) {
                std::cerr << "Error: --recursive is only valid for folders.\n";
                return 1;
            }
            std::string rel = sandboxed_fs::remove_file_sandboxed(root.string(), target);
            std::cout << "Deleted file " << rel << '\n';
            return 0;
        }

        std::string rel = sandboxed_fs::remove_dir_sandboxed(root.string(), target, recursive);
        std::cout << "Deleted folder " << rel << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "delete failed: " << e.what() << '\n';
        return 2;
    }
}