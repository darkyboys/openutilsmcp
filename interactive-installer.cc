#include "color.hh"
#include <filesystem>
#include <iostream>
#include <ostream>
#include <limits>

inline bool yes(char c){
    if (c == 'y' or c == 'Y'){
        return true;
    }
    return false;
}

int main(){

    color::print("Welcome to the Interactive CLI Installer of OpenUtilsMCP!", color::cyan);
    
    std::cout << "\n\n";

    color::print("Sit back and relax!\n", color::white);
    color::print("Because the installation might take a little bit of time.\n", color::white);

    std::cout << "\n\n";

    color::print("The installation will take a few steps. All you need to do is to enter yes or no. That's it.\n", color::cyan);
    color::print("Please read the things before proceeding!\n", color::yellow);

    color::print("So are you ready for the installation ? (yes / no): ", color::cyan);
    char c;
    std::cin>>c;
    if (not yes(c)){
        color::print("Alright. Not installing anything.\nHave a nice time :)\n", color::bright_white);
        return 0;
    }

    std::cout << "Alright. This is where the installation will start. You will be asked several questions.\n"
              << "All you need to do is mostly answer in yes or no and when prompted for the sudo password please provide the password.\n"
              << "The password is used mainly for moving the installation files. None of your data is sent anywhere.\n"
              << "So do not hesistate to provide the password when prompted. This script is also completely open source and safe (If you downloaded from the official github.com/darkyboys source)\n";

    std::cout << "\n\n";

    color::print ("The installation starts from here:\n\n", color::cyan);

    bool show_commands = false;
    color::print("Step 1> Do you want to see the installation commands live ? (yes / no): ", color::green);
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::cin>>c;
    if (yes(c)){
        color::print("From now you will be able to see all the installation commands!\n", color::bright_white);
        show_commands = true;
    }

    std::cout << "\n\n";
    color::print ("Step 2> Creating the actual MCP Server...\n", color::green);
    if (show_commands){
        std::cout << color::yellow << " -> ";
        color::print("g++ main.cc -o openutilsmcp -O2 -Wall\n", color::bright_magenta);
    }
    std::cout << std::flush;
    if (std::system("g++ main.cc -o openutilsmcp -O2 -Wall") != 0){
        color::print("An error occured.\nAborting the installation :(\n", color::red);
        return 1;
    } 




    std::cout << "\n\n";
    color::print ("Step 3> Creating the Utilities directory...\n", color::green);
    if (show_commands){
        std::cout << color::yellow << " -> ";
        color::print("mkdir -p ~/.local/share/openutilsmcp/utils 2>/dev/null\n", color::bright_magenta);
    }
    std::cout << std::flush;
    std::system("mkdir -p ~/.local/share/openutilsmcp/utils 2>/dev/null");
    color::print("If you ever want to install a utility then the installation path shall be: ~/.local/share/openutilsmcp/utils\nAny utilities here will be immediately used when needed!\n", color::yellow);





    std::cout << "\n\n";
    color::print ("Step 3> Creating the Workspace directory...\n", color::green);
    if (show_commands){
        std::cout << color::yellow << " -> ";
        color::print("mkdir -p ~/.local/share/openutilsmcp/workspace 2>/dev/null\n", color::bright_magenta);
    }
    std::cout << std::flush;
    std::system("mkdir -p ~/.local/share/openutilsmcp/workspace 2>/dev/null");
    color::print("All the files your ai will create using the default utilities of OpenUtilsMCP will be created at: ~/.local/share/openutilsmcp/workspace\nFeel free to visit there to see the files!\nFeel free to make a link of this directory ;)\n", color::yellow);




    color::print("Step 4> Do you want to install the pre built utilities ? (yes / no): ", color::green);
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::cin>>c;
    if (yes(c)){
        if (not std::filesystem::is_directory("utils")){
            std::cerr << color::red << "Due to an error!\nYou can not install the builtin utilities right now. Please try again later :(\n"<<color::reset;
        }
        for (auto& entry : std::filesystem::directory_iterator("utils")){
            if (entry.is_regular_file()){
                std::size_t pos_cc = entry.path().string().rfind(".cc");
                if (pos_cc != std::string::npos){
                    // std::cout << entry.path().string();
                    std::string file_name = entry.path().string().substr(6);
                    std::string actual_file_name;
                    for (char& x : file_name)
                        if (x == '.'){
                            break;
                        }
                        else {
                            actual_file_name += x;
                        }
                        
                    // std::cout << actual_file_name<<'\n';

                    color::print("  Creating the " + actual_file_name + " utility...\n", color::green);
                    if (show_commands){
                        std::cout << color::yellow << "   -> ";
                        color::print("g++ utils/" + actual_file_name + ".cc -o ~/.local/share/openutilsmcp/utils/" + actual_file_name + " -O2 -Wall\n", color::bright_magenta);
                    }
                    std::cout << std::flush;
                    if (std::system(std::string("g++ utils/" + actual_file_name + ".cc -o ~/.local/share/openutilsmcp/utils/" + actual_file_name + " -O2 -Wall").c_str()) != 0){
                        color::print("An error occured.\nAborting the installation :(\n", color::red);
                        return 1;
                    } 
                }
            }
            
        }
    }







    color::print("Step 5> Installing the mcp server.\nThis may ask you for your sudo's password.\nPlease provide the sudo's password if asked because this needs moving the mcp server's binary to /usr/local/bin.\nThis is completely safe as long as you have the server downloaded from the official sources.\n", color::green);
    if (show_commands){
        std::cout << color::yellow << "   -> ";
        color::print("sudo mv openutilsmcp /usr/local/bin\n", color::bright_magenta);
                    
    }
    if (std::system ("sudo mv openutilsmcp /usr/local/bin") != 0){
        color::print("An error occured.\nAborting the installation :(\n", color::red);
        return 1;
    }




    std::cout << "The installation is successfully completed! Thanks for installing :)\n";


}


