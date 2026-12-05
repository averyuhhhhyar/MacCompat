// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

struct MaccompatFixtureProgramVars;

#define MACCOMPAT_FIXTURE_INITIALIZER(name)                                                        \
    __attribute__((constructor)) static void name(int argc, const char* argv[],                    \
                                                  const char* envp[], const char* apple[],         \
                                                  const struct MaccompatFixtureProgramVars* vars)

static inline int maccompat_fixture_arguments_ok(int argc, const char* argv[], const char* envp[],
                                                 const char* apple[],
                                                 const struct MaccompatFixtureProgramVars* vars)
{
    return argc == 1 && argv && argv[0] && argv[0][0] == 'f' && !argv[1] && envp && envp[0] &&
           envp[0][0] == 'e' && !envp[1] && apple && apple[0] && apple[0][0] == 'a' && !apple[1] &&
           !vars;
}
