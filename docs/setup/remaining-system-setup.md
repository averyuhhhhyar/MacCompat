# Remaining system setup

**No privileged step is required to develop or run the hooks on this checkout.** The `clang-format`
and `clang-tidy` system commands and Valgrind were missing, and `sudo -n -l` required interactive
authentication. The two LLVM 21 tools were extracted from Ubuntu's configured archive into
ignored `.local-tools/`; `scripts/llvm-tool` and the hooks find them without a `PATH` change.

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
