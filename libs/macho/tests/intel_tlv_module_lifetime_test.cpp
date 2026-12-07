// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <thread>

#include <dlfcn.h>

namespace
{
bool check_reload_without_tls(const char* path)
{
    for (int load = 1; load <= 2; ++load)
    {
        void* module = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!module)
        {
            std::fprintf(stderr, "non-TLS load %d: %s\n", load, dlerror());
            return false;
        }
        const auto next_use = reinterpret_cast<unsigned (*)()>(dlsym(module, "next_non_tls_use"));
        if (!next_use)
        {
            std::fprintf(stderr, "dlsym next_non_tls_use: %s\n", dlerror());
            dlclose(module);
            return false;
        }
        const unsigned first = next_use();
        const unsigned second = next_use();
        if (dlclose(module) != 0)
        {
            std::fprintf(stderr, "non-TLS close %d: %s\n", load, dlerror());
            return false;
        }
        if (first != 1 || second != 2)
        {
            std::fprintf(stderr, "non-TLS load %d: expected uses 1, 2; got %u, %u\n", load, first,
                         second);
            return false;
        }
    }
    return true;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 3 || !check_reload_without_tls(argv[1]))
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
    void* client = dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD);
    if (client)
    {
        std::fputs("TLV client remained loaded after dlclose\n", stderr);
        dlclose(client);
    }
    void* resident = dlopen(argv[2], RTLD_NOW | RTLD_NOLOAD);
    if (!resident)
    {
        std::fputs("TLV cleanup was unloaded before worker exit\n", stderr);
        std::_Exit(EXIT_FAILURE);
    }
    const bool released = dlclose(resident) == 0;
    exit_worker.count_down();
    worker.join();
    if (!value_matches)
    {
        std::fputs("worker did not read the TLV template value\n", stderr);
    }
    return value_matches && closed && !client && released ? EXIT_SUCCESS : EXIT_FAILURE;
}
