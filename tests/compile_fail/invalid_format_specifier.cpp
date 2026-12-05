#include <logic_compat/logging.hpp>

int main()
{
    logic_compat::log_info("invalid specifier {:Q}", 7);
}
