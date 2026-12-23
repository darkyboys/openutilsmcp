
#ifndef COLOR_HPP
#define COLOR_HPP

#include <iostream>
#include <string>

namespace color {

    inline constexpr const char* reset   = "\033[0m";

    // Regular colors
    inline constexpr const char* black   = "\033[30m";
    inline constexpr const char* red     = "\033[31m";
    inline constexpr const char* green   = "\033[32m";
    inline constexpr const char* yellow  = "\033[33m";
    inline constexpr const char* blue    = "\033[34m";
    inline constexpr const char* magenta = "\033[35m";
    inline constexpr const char* cyan    = "\033[36m";
    inline constexpr const char* white   = "\033[37m";

    // Bright colors
    inline constexpr const char* bright_black   = "\033[90m";
    inline constexpr const char* bright_red     = "\033[91m";
    inline constexpr const char* bright_green   = "\033[92m";
    inline constexpr const char* bright_yellow  = "\033[93m";
    inline constexpr const char* bright_blue    = "\033[94m";
    inline constexpr const char* bright_magenta = "\033[95m";
    inline constexpr const char* bright_cyan    = "\033[96m";
    inline constexpr const char* bright_white   = "\033[97m";

    // Text styles
    inline constexpr const char* bold      = "\033[1m";
    inline constexpr const char* dim       = "\033[2m";
    inline constexpr const char* italic    = "\033[3m";
    inline constexpr const char* underline = "\033[4m";
    inline constexpr const char* blink     = "\033[5m";
    inline constexpr const char* reverse   = "\033[7m";
    inline constexpr const char* hidden    = "\033[8m";
    inline constexpr const char* strike    = "\033[9m";

    // Background colors
    inline constexpr const char* bg_black   = "\033[40m";
    inline constexpr const char* bg_red     = "\033[41m";
    inline constexpr const char* bg_green   = "\033[42m";
    inline constexpr const char* bg_yellow  = "\033[43m";
    inline constexpr const char* bg_blue    = "\033[44m";
    inline constexpr const char* bg_magenta = "\033[45m";
    inline constexpr const char* bg_cyan    = "\033[46m";
    inline constexpr const char* bg_white   = "\033[47m";

    inline void print(const std::string& text,
                      const char* color_code = reset) {
        std::cout << color_code << text << reset;
    }

    inline std::string wrap(const std::string& text,
                            const char* color_code) {
        return std::string(color_code) + text + reset;
    }

}

#endif
