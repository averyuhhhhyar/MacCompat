// SPDX-License-Identifier: GPL-3.0-or-later
#include "sdl_window_fixture.hpp"

#include <charconv>
#include <cstdlib>
#include <iostream>
#include <string_view>

int main(int argc, char** argv)
{
    const bool check_drawn_pid = argc == 3 && std::string_view(argv[2]) == "--check-drawn-pid";
    const bool by_class = argc == 4 && std::string_view(argv[2]) == "--window-class" && *argv[3];
    if (argc != 2 && !check_drawn_pid && !by_class)
    {
        std::cerr << "Usage: color-window-observer LAUNCHER_PID "
                     "[--check-drawn-pid | --window-class NAME]\n";
        return EXIT_FAILURE;
    }
    const std::string_view input(argv[1]);
    unsigned long pid = 0;
    const auto end = input.data() + input.size();
    const auto parsed = std::from_chars(input.data(), end, pid);
    if (parsed.ec != std::errc{} || parsed.ptr != end || pid == 0)
    {
        std::cerr << "Invalid launcher PID\n";
        return EXIT_FAILURE;
    }
    return observe_standalone_gui(pid, check_drawn_pid, by_class ? argv[3] : "") ? EXIT_SUCCESS
                                                                                 : EXIT_FAILURE;
}
