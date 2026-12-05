// SPDX-License-Identifier: GPL-3.0-or-later
#include "sdl_window_fixture.hpp"

#include <charconv>
#include <cstdlib>
#include <iostream>
#include <string_view>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: color-window-observer LAUNCHER_PID\n";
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
    return observe_standalone_gui(pid) ? EXIT_SUCCESS : EXIT_FAILURE;
}
