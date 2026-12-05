// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>

int main()
{
    logic_compat::log_info("expected integer {:d}", "not an integer");
}
