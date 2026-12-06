# Remaining system setup

`scripts/llvm-tool` checks for the LLVM 21 tools on `PATH` and under the ignored
`.local-tools/usr/bin/` directory. Valgrind is optional for non-sanitized builds.

To install all three system-wide on this host, from an interactive terminal:

```sh
sudo apt-get update
sudo apt-get install clang-format clang-tidy valgrind
clang-format --version
clang-tidy --version
valgrind --version
```

No extra GUI or kernel tools package is required. The optional display and performance-tool
limitations are in [environment.md](environment.md).
