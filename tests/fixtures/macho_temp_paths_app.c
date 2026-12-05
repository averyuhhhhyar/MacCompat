// SPDX-License-Identifier: GPL-3.0-or-later

extern char* mkdtemp(char* path_template);
extern int mkstemps(char* path_template, int suffix_length);
extern int close(int descriptor);
extern long write(int descriptor, const void* buffer, unsigned long size);
extern int strcmp(const char* left, const char* right);
extern int* __error(void);

int main(void)
{
    char directory[] = "dirXXXXXX";
    char first[] = "fileXXXXXX.png";
    char second[] = "fileXXXXXX.png";
    static const char data[] = "guest temporary file\n";
    int* const error = __error();
    *error = 123;
    if (mkdtemp(directory) != directory || *error != 123 || strcmp(directory, "dirXXXXXX") == 0)
    {
        return 1;
    }
    const int first_fd = mkstemps(first, 4);
    if (first_fd < 0 || *error != 123 || strcmp(first + 10, ".png") != 0 ||
        write(first_fd, data, sizeof(data) - 1) != (long)(sizeof(data) - 1) || close(first_fd) != 0)
    {
        return 2;
    }
    const int second_fd = mkstemps(second, 4);
    if (second_fd < 0 || *error != 123 || strcmp(second + 10, ".png") != 0 ||
        strcmp(first, second) == 0 || close(second_fd) != 0)
    {
        return 3;
    }
    char invalid[] = "badXX";
    char slash_suffix[] = "fileXXXXXX/a";
    if (mkstemps(first, -1) != -1 || *error != 22 || mkstemps(first, 100) != -1 || *error != 22 ||
        mkstemps(slash_suffix, 2) != -1 || *error != 22 || mkdtemp(invalid) || *error != 22 ||
        strcmp(invalid, "badXX") != 0)
    {
        return 4;
    }
    char missing[] = "missing-parent/dirXXXXXX";
    return !mkdtemp(missing) && *error == 2 ? 0 : 5;
}
