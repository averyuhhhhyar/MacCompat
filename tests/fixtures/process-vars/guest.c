// SPDX-License-Identifier: GPL-3.0-or-later
struct mach_header_64
{
    unsigned magic, cpu_type, cpu_subtype, file_type, commands, command_bytes, flags, reserved;
};

struct ProgramVars
{
    const struct mach_header_64* header;
    int* argc;
    char*** argv;
    char*** environment;
    char** program_name;
};

extern const struct mach_header_64 _mh_execute_header;
extern struct mach_header_64* _NSGetMachExecuteHeader(void);
extern int* _NSGetArgc(void);
extern char*** _NSGetArgv(void);
extern char*** _NSGetEnviron(void);
extern char** _NSGetProgname(void);
extern char** environ;
extern char* __progname;
extern char* getenv(const char*);
extern int strcmp(const char*, const char*);
extern int strncmp(const char*, const char*, unsigned long);
extern int __cxa_atexit(void (*)(void*), void*, void*);
extern void abort(void);
extern long write(int, const void*, unsigned long);

static const struct ProgramVars* saved;
static char** original_argv;
static char** original_envp;
static char** original_apple;
static char short_entry[] = "X=short";
static char bad_entry[] = "BROKEN";
static char first_entry[] = "XY=first";
static char second_entry[] = "XY=second";
static char empty_value[] = "EMPTY=";
static char* replacement_env[] = {bad_entry,    short_entry, first_entry,
                                  second_entry, empty_value, 0};
static char* replacement_args[] = {short_entry, 0};

static int crt_aliases(const struct ProgramVars* vars)
{
    return vars && vars->argc == _NSGetArgc() && vars->argv == _NSGetArgv() &&
           vars->environment == &environ && vars->environment == _NSGetEnviron() &&
           vars->program_name == &__progname && vars->program_name == _NSGetProgname() &&
           vars->header == _NSGetMachExecuteHeader() && vars->header == &_mh_execute_header;
}

__attribute__((constructor)) static void startup(int argc, char** argv, char** envp, char** apple,
                                                 const struct ProgramVars* vars)
{
    saved = 0;
    if (!crt_aliases(vars) || vars->header->magic != 0xfeedfacf || vars->header->file_type != 2 ||
        !vars->header->commands || !vars->header->command_bytes || argc != 3 ||
        *vars->argc != argc || *vars->argv != argv || !argv[0] || !argv[1] || !argv[2] || argv[3] ||
        *vars->environment != envp || !envp || envp[0] || !apple || !apple[0] || apple[1] ||
        envp != argv + argc + 1 || apple != envp + 1 ||
        strncmp(apple[0], "executable_path=/", 17) || strcmp(apple[0] + 16, argv[2]) ||
        !__progname || strcmp(__progname, "ProcessVars") || getenv("MACCOMPAT_HOST_ONLY") ||
        getenv("executable_path"))
    {
        return;
    }
    saved = vars;
    original_argv = argv;
    original_envp = envp;
    original_apple = apple;
    *vars->argc = 1;
    *vars->argv = replacement_args;
    environ = replacement_env;
    *vars->program_name = bad_entry;
}

static void at_exit(void* argument)
{
    if (argument != saved || !crt_aliases(saved) || *saved->argc != 1 ||
        *saved->argv != replacement_args || *saved->environment != replacement_env ||
        *saved->program_name != bad_entry || strcmp(original_argv[1], "!ayload") ||
        original_envp[0] || !original_apple[0] || getenv("XY") != first_entry + 3)
    {
        abort();
    }
    const char marker[] = "CRT exit callback\n";
    if (write(1, marker, sizeof(marker) - 1) != (long)(sizeof(marker) - 1))
    {
        abort();
    }
}

int main(int argc, char** argv, char** envp, char** apple)
{
    if (!saved || argc != 3 || argv != original_argv || envp != original_envp ||
        apple != original_apple || strcmp(argv[1], "payload") || !crt_aliases(saved) ||
        *_NSGetArgc() != 1 || *_NSGetArgv() != replacement_args || __progname != bad_entry ||
        getenv("XY") != first_entry + 3 || getenv("XY=ignored") != first_entry + 3 ||
        getenv("X") != short_entry + 2 || getenv("EMPTY") != empty_value + 6 || getenv("BROKEN") ||
        getenv("XYZ") || getenv(0) || getenv("MACCOMPAT_HOST_ONLY"))
    {
        return 41;
    }
    *_NSGetEnviron() = 0;
    if (environ || getenv("XY"))
    {
        return 42;
    }
    argv[1][0] = '!';
    environ = replacement_env;
    return __cxa_atexit(at_exit, (void*)saved, 0) == 0 ? 0 : 43;
}
