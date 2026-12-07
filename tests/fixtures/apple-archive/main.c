// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct AAByteStreamImpl* Stream;
extern Stream AAFileStreamOpenWithPath(const char* path, int flags, unsigned short mode);
extern long AAByteStreamRead(Stream stream, void* buffer, unsigned long size);
extern int AAByteStreamClose(Stream stream);
extern long write(int fd, const void* buffer, unsigned long size);

int main(int argc, char** argv)
{
    if (argc != 4 || AAFileStreamOpenWithPath(argv[2], 0, 0) || AAByteStreamClose(0) != 0)
    {
        return 1;
    }
    // The read-only subset must reject Darwin O_TRUNC and O_CREAT before changing either path.
    if (AAFileStreamOpenWithPath(argv[1], 0x400, 0) ||
        AAFileStreamOpenWithPath(argv[2], 0x201, 0600))
    {
        return 7;
    }

    unsigned char bytes[64];
    Stream directory = AAFileStreamOpenWithPath(argv[3], 0, 0);
    if (!directory || AAByteStreamRead(directory, bytes, 1) >= 0 || AAByteStreamClose(directory))
    {
        return 2;
    }

    // More opens than the test process's descriptor limit: each close must release its fd.
    for (int i = 0; i < 128; ++i)
    {
        Stream stream = AAFileStreamOpenWithPath(argv[1], 0, 0);
        if (!stream || AAByteStreamClose(stream))
        {
            return 3;
        }
    }

    Stream stream = AAFileStreamOpenWithPath(argv[1], 0, 0);
    if (!stream || AAByteStreamRead(stream, bytes, 0) != 0 ||
        AAByteStreamRead(stream, bytes, 7) != 7)
    {
        return 4;
    }
    Stream independent = AAFileStreamOpenWithPath(argv[1], 0, 0);
    unsigned char first = 0;
    if (!independent || AAByteStreamRead(independent, &first, 1) != 1 || first != bytes[0] ||
        AAByteStreamClose(independent) || write(1, bytes, 7) != 7)
    {
        return 5;
    }
    long count = AAByteStreamRead(stream, bytes, sizeof(bytes));
    if (count != 29 || write(1, bytes, (unsigned long)count) != count ||
        AAByteStreamRead(stream, bytes, 1) != 0 || AAByteStreamClose(stream))
    {
        return 6;
    }
    return 73;
}
