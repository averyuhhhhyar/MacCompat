// SPDX-License-Identifier: GPL-3.0-or-later
// Dependency of macho_launch_app.c. Its initializer must run first.

int launch_dep_order;
int launch_dep_argument_count = -1;
static int launch_sequence;

int launch_next_sequence(void)
{
    return ++launch_sequence;
}

__attribute__((constructor)) static void initialize(int argc, char** argv, char** envp,
                                                    char** apple, const void* vars)
{
#ifdef LAUNCH_INVALID_PLAN
    // The executable's initializer plan is invalid, so nothing may run.
    __builtin_trap();
#endif
    if (argv && argv[0] && envp && !*envp && apple && *apple && !apple[1] && vars)
    {
        launch_dep_argument_count = argc;
    }
    launch_dep_order = launch_next_sequence();
}
