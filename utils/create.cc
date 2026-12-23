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

std::string to_relative_output(const fs::path& root, std::string_view full_path) {
    std::error_code ec;
    fs::path canon_root = fs::canonical(root, ec);
    fs::path base = ec ? root : canon_root;
    fs::path rel = fs::relative(fs::path(full_path), base, ec);
    if (ec || rel.empty() || rel == ".") {
        return std::string(full_path);
    }
    return rel.generic_string();
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "-d") {
        std::cout
            << "create creates a file or folder inside the workspace sandbox. "
            << "Usage: create file <path> [content] | create folder <path> | -d\n";
        return 0;
    }

    if (argc < 3) {
        std::cerr << "Error: Usage: create file <path> [content] | create folder <path> | -d\n";
        return 1;
    }

    std::string_view kind = argv[1];
    std::string_view target = argv[2];

    try {
        fs::path root = expand_workspace_root();
        fs::create_directories(root);

        if (kind == "file") {
            if (argc > 4) {
                std::cerr << "Error: Too many arguments for 'create file'.\n";
                return 1;
            }
            std::string_view content = (argc == 4) ? std::string_view(argv[3]) : std::string_view{};
            std::string written = sandboxed_fs::write_file_sandboxed(
                root.string(),
                target,
                content,
                /*create_dirs=*/true,
                /*overwrite=*/false
            );
            std::cout << "Created file " << to_relative_output(root, written) << '\n';
            return 0;
        }

        if (kind == "folder" || kind == "dir" || kind == "directory") {
            if (argc != 3) {
                std::cerr << "Error: 'create folder' takes only <path>.\n";
                return 1;
            }
            std::string created = sandboxed_fs::mkdir_sandboxed(root.string(), target);
            std::cout << "Created folder " << to_relative_output(root, created) << '\n';
            return 0;
        }

        std::cerr << "Error: Unknown type '" << kind << "'. Expected 'file' or 'folder'.\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "create failed: " << e.what() << '\n';
        return 2;
    }
}