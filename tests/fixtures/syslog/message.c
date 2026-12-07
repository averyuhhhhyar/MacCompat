// SPDX-License-Identifier: GPL-3.0-or-later
extern void guest_syslog(int priority, const char* format, ...) __asm__("_syslog$DARWIN_EXTSN");

int main(int argc, char** argv)
{
    (void)argv;
    if (argc > 2)
    {
        guest_syslog(3, "%4096s", "end");
        guest_syslog(3, "%4097s", "end");
        guest_syslog(3, "%5120s", "end");
        guest_syslog(3, "%262144s", "end");
        return 73;
    }
    if (argc > 1)
    {
        char name[705];
        for (unsigned i = 0; i < 702; ++i)
        {
            name[i] = 'A';
        }
        name[702] = name[703] = '\n';
        name[704] = '\0';
        guest_syslog(3, "long:%%:%s", name);
        guest_syslog(3, "before NUL\n%cafter NUL", 0);
        int untouched = 97;
        guest_syslog(3, "unsupported%n", &untouched);
        return untouched == 97 ? 73 : 12;
    }
    guest_syslog(3,
                 "dynamic_cast error 1: Both of the following type_info's should have public "
                 "visibility. At least one of them is hidden. %s, %s.\n",
                 "Static%s", "Dest%n");
    guest_syslog(3,
                 "dynamic_cast error 2: One or more of the following type_info's has hidden "
                 "visibility or is defined in more than one translation unit. They should all "
                 "have public visibility. %s, %s, %s.\n",
                 "Static%s", "Dynamic{}", "Dest%n");
    return 73;
}
