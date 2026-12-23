#include "sandboxed_fs.hh"
#include <filesystem>
#include <iostream>

int main(int argc, char** argv){

    std::string workspace_root = "~/.local/share/openutilsmcp/workspace/";
    std::system (std::string(
        "mkdir -p " + workspace_root + " 2>/dev/null"
    ).c_str());

    if (argc > 2){
        std::cout << "Error: Accept only one argument as -d for description or none.\n";
        return 1;
    }

    if (argc == 2){
        std::string arg = argv[1];
        if (arg == "-d"){
            std::cout << "clean_workspace completely removes all the files and folders from the workspace. To make it fresh and new. Warning! Once removed the data can not be bringed back.\n";
            return 0;
        }
        else {
            std::cout << "Error: Unknown argument.\n";
            return 1;
        }
    }

    std::system (std::string(
        "rm -rf " + workspace_root + "/*"
    ).c_str());
    
    return 0;

}