// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <thread>

#include <dlfcn.h>

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        return EXIT_FAILURE;
    }
    void* module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module)
    {
        std::fprintf(stderr, "dlopen: %s\n", dlerror());
        return EXIT_FAILURE;
    }
    const auto access_tlv = reinterpret_cast<bool (*)()>(dlsym(module, "access_scoped_tlv"));
    if (!access_tlv)
    {
        std::fprintf(stderr, "dlsym: %s\n", dlerror());
        dlclose(module);
        return EXIT_FAILURE;
    }

    std::latch storage_destroyed(1), exit_worker(1);
    bool value_matches = false;
    std::jthread worker(
        [&]
        {
            value_matches = access_tlv();
            storage_destroyed.count_down();
            exit_worker.wait();
        });
    storage_destroyed.wait();
    const bool closed = dlclose(module) == 0;
    if (!closed)
    {
        std::fprintf(stderr, "dlclose: %s\n", dlerror());
    }
    // Verify the pending destructor still has a resident module before permitting thread exit.
    void* resident = dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD);
    if (!resident)
    {
        std::fputs("TLV module was unloaded before worker exit\n", stderr);
        std::_Exit(EXIT_FAILURE);
    }
    const bool released = dlclose(resident) == 0;
    exit_worker.count_down();
    worker.join();
    if (!value_matches)
    {
        std::fputs("worker did not read the TLV template value\n", stderr);
    }
    return value_matches && closed && released ? EXIT_SUCCESS : EXIT_FAILURE;
}
