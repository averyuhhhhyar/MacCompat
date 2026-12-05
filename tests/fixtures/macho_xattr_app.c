// SPDX-License-Identifier: GPL-3.0-or-later

extern long getxattr(const char* path, const char* name, void* value, unsigned long size,
                     unsigned int position, int options);
extern int removexattr(const char* path, const char* name, int options);
extern int* __error(void);

enum
{
    nofollow = 1,
    permission = 1,
    no_entry = 2,
    fault = 14,
    invalid = 22,
    range = 34,
    no_attribute = 93,
    sentinel = 123,
};

int main(int argc, char** argv)
{
    if (argc != 4)
    {
        return 1;
    }
    const char* const path = argv[1];
    const char* const link = argv[2];
    const char* const missing_path = argv[3];
    const char* const name = "com.apple.quarantine";
    int* const error = __error();
    unsigned char value[3] = {0};
    *error = sentinel;
    if (getxattr(path, name, 0, 0, 0, nofollow) != 3 || *error != sentinel ||
        getxattr(path, name, 0, 1, 0, nofollow) != 3 || *error != sentinel ||
        getxattr(path, name, value, sizeof(value), 0, nofollow) != 3 || *error != sentinel ||
        value[0] != 'x' || value[1] != 0 || value[2] != 'y')
    {
        return 2;
    }
    if (getxattr(path, name, value, 2, 0, 0) != -1 || *error != range ||
        getxattr(path, name, value, 0, 0, 0) != -1 || *error != range ||
        getxattr(path, name, value, sizeof(value), 1, 0) != -1 || *error != invalid ||
        getxattr(path, name, 0, 0, 0, 8) != -1 || *error != invalid ||
        removexattr(path, name, 8) != -1 || *error != invalid)
    {
        return 3;
    }
    if (getxattr(missing_path, name, 0, 0, 0, 0) != -1 || *error != no_entry ||
        removexattr(missing_path, name, 0) != -1 || *error != no_entry)
    {
        return 4;
    }
    if (getxattr(link, name, 0, 0, 0, nofollow) != -1 || removexattr(link, name, nofollow) != -1 ||
        getxattr(link, name, 0, 0, 0, 0) != 3)
    {
        return 5;
    }
    *error = sentinel;
    if (removexattr(path, name, nofollow) != 0 || *error != sentinel ||
        getxattr(path, name, 0, 0, 0, nofollow) != -1 || *error != no_attribute ||
        removexattr(path, name, nofollow) != -1 || *error != no_attribute)
    {
        return 6;
    }
    const char* const control = "security.maccompat-control";
    if (getxattr(path, control, value, sizeof(value), 0, 0) != 1 || value[0] != 'c' ||
        removexattr(link, control, 0) != 0 || getxattr(path, control, 0, 0, 0, 0) != -1 ||
        *error != no_attribute)
    {
        return 7;
    }
    if (getxattr(path, 0, 0, 0, 0, 0) != -1 || *error != fault || removexattr(path, "", 0) != -1 ||
        *error != invalid || removexattr(path, "com.apple.system.maccompat-control", 0) != -1 ||
        *error != permission)
    {
        return 8;
    }
    return 0;
}
