// SPDX-License-Identifier: GPL-3.0-or-later

// Intel FILE prefix through the descriptor callbacks; fopen handles stay opaque.
typedef struct
{
    unsigned char* next;
    int read_space;
    int write_space;
    short flags;
    short descriptor;
    struct
    {
        unsigned char* base;
        int size;
    } buffer;
    int line_buffer_limit;
    void* cookie;
    int (*close_fd)(void*);
    int (*read_fd)(void*, char*, int);
    long long (*seek_fd)(void*, long long, int);
    int (*write_fd)(void*, const char*, int);
} GuestStream;

_Static_assert(_Alignof(GuestStream) == 8, "Intel FILE alignment");
_Static_assert(__builtin_offsetof(GuestStream, flags) == 16, "Intel FILE flags");
_Static_assert(__builtin_offsetof(GuestStream, descriptor) == 18, "Intel FILE descriptor");
_Static_assert(__builtin_offsetof(GuestStream, cookie) == 48, "Intel FILE cookie");
_Static_assert(__builtin_offsetof(GuestStream, close_fd) == 56, "Intel FILE close callback");
_Static_assert(__builtin_offsetof(GuestStream, read_fd) == 64, "Intel FILE read callback");
_Static_assert(__builtin_offsetof(GuestStream, seek_fd) == 72, "Intel FILE seek callback");
_Static_assert(__builtin_offsetof(GuestStream, write_fd) == 80, "Intel FILE write callback");

extern GuestStream* __stderrp;
extern GuestStream* __stdinp;
extern GuestStream* __stdoutp;
extern int getc(GuestStream*);
extern int ungetc(int, GuestStream*);
extern long getline(char**, unsigned long*, GuestStream*);
extern int fflush(GuestStream*);
extern int feof(GuestStream*);
extern void flockfile(GuestStream*);
extern void funlockfile(GuestStream*);
extern int fseeko(GuestStream*, long long, int);
extern long long ftello(GuestStream*);
extern int fprintf(GuestStream*, const char*, ...);
extern void free(void*);
extern int fileno(GuestStream* stream);
extern unsigned long fwrite(const void* data, unsigned long size, unsigned long count,
                            GuestStream* stream);
extern int fputc(int byte, GuestStream* stream);
extern int putc(int byte, GuestStream* stream);
extern int ferror(GuestStream* stream);
extern void clearerr(GuestStream* stream);
extern GuestStream* fopen(const char* path, const char* mode);
extern int fseek(GuestStream* stream, long offset, int origin);
extern long ftell(GuestStream* stream);
extern void rewind(GuestStream* stream);
extern unsigned long fread(void* data, unsigned long size, unsigned long count,
                           GuestStream* stream);
extern int fclose(GuestStream* stream);
extern int close(int descriptor);
extern int* __error(void);
extern int strcmp(const char* left, const char* right);
extern void* dlsym(void* handle, const char* symbol);

static const unsigned char payload[] = {'A', 0, 0x80, 'B', 0xff, 0};

static int stderr_error_is(GuestStream* stream, int expected)
{
    return (ferror(stream) != 0) == expected && ((stream->flags & 0x40) != 0) == expected;
}

static int check_callbacks(GuestStream* stream, int* guest_errno)
{
    void* const cookie = stream->cookie;
    if (cookie != stream || !stream->close_fd || !stream->read_fd || !stream->seek_fd ||
        !stream->write_fd)
    {
        return 35;
    }
    const long start = ftell(stream);
    const long long wide_offset = 1LL << 32;
    *guest_errno = 123;
    if (start < 0 || stream->seek_fd(cookie, wide_offset, 0) != wide_offset ||
        stream->seek_fd(cookie, start, 0) != start ||
        stream->write_fd(cookie, (const char*)payload, sizeof(payload)) != sizeof(payload) ||
        ftell(stream) != start + (long)sizeof(payload) ||
        stream->seek_fd(cookie, -(long long)sizeof(payload), 1) != start || *guest_errno != 123)
    {
        return 36;
    }

    char bytes[sizeof(payload)];
    if (fread(bytes, 1, 1, stream) != 0 || *guest_errno != 9 || !stderr_error_is(stream, 1))
    {
        return 37;
    }
    // Raw reads use the descriptor's access mode and leave FILE indicators alone.
    *guest_errno = 123;
    if (stream->read_fd(cookie, bytes, sizeof(bytes)) != sizeof(bytes) ||
        __builtin_memcmp(bytes, payload, sizeof(bytes)) != 0 || *guest_errno != 123 ||
        !stderr_error_is(stream, 1))
    {
        return 38;
    }
    clearerr(stream);
    if (stream->read_fd(cookie, bytes, 1) != 0 || *guest_errno != 123 || stream->flags != 0x0a ||
        stream->close_fd(cookie) != 0 || *guest_errno != 123 || stream->descriptor != 2)
    {
        return 39;
    }
    if (stream->read_fd(cookie, bytes, 1) != -1 || *guest_errno != 9 || stream->flags != 0x0a ||
        !stderr_error_is(stream, 0))
    {
        return 40;
    }
    return 0;
}

static int check_output(GuestStream* stream, const char* path, int* guest_errno)
{
    GuestStream* const reader = fopen(path, "rb");
    // Start after any launcher diagnostics already written to descriptor 2.
    if (!reader || fseek(reader, 0, 2) != 0)
    {
        return 12;
    }
    if (fwrite(payload, 2, 3, stream) != 3)
    {
        return 13;
    }
    unsigned char bytes[sizeof(payload) + 1];
    if (fread(bytes, 1, sizeof(bytes), reader) != sizeof(payload) ||
        __builtin_memcmp(bytes, payload, sizeof(payload)) != 0)
    {
        return 14;
    }
    // The extra byte requested above reached EOF. Clear it on the reader only.
    if (fseek(reader, 0, 1) != 0 || fputc(0x1fe, stream) != 0xfe)
    {
        return 15;
    }
    if (fread(bytes, 1, 2, reader) != 1 || bytes[0] != 0xfe)
    {
        return 16;
    }

    const long end = ftell(reader);
    if (end < 1 || ftell(stream) != end || fseek(stream, -1, 1) != 0 || ftell(stream) != end - 1)
    {
        return 22;
    }
    // Descriptor 2 can read the last byte, but its Darwin FILE is write-only.
    *guest_errno = 0;
    if (fread(bytes, 1, 1, stream) != 0 || *guest_errno != 9 || !stderr_error_is(stream, 1))
    {
        return 23;
    }
    if (fseek(stream, 0, 2) != 0 || fseek(reader, 0, 1) != 0 || putc(0x1fd, stream) != 0xfd ||
        !stderr_error_is(stream, 1) || fread(bytes, 1, 2, reader) != 1 || bytes[0] != 0xfd)
    {
        return 24;
    }
    rewind(stream);
    if (ftell(stream) != 0 || !stderr_error_is(stream, 0))
    {
        return 25;
    }
    return fclose(reader) == 0 ? 0 : 17;
}

static int check_reassignment(GuestStream** slot, GuestStream* saved, const char* path)
{
    GuestStream* const writer = fopen(path, "wb");
    if (!writer || writer == saved)
    {
        return 26;
    }
    *slot = writer;
    unsigned char bytes[2];
    const int rejected = __stderrp == writer && fileno(saved) == 2 && ferror(writer) == 0 &&
                         fread(bytes, 1, 1, __stderrp) == 0 && ferror(__stderrp) != 0 &&
                         stderr_error_is(saved, 0);
    clearerr(writer);
    const int written = ferror(writer) == 0 && putc(0x180, __stderrp) == 0x80;
    *slot = saved;
    if (__stderrp != saved || !rejected || !written)
    {
        return 27;
    }
    GuestStream* const reader = fopen(path, "rb");
    if (!reader)
    {
        return 28;
    }
    if (fread(bytes, 1, sizeof(bytes), reader) != 0 || ferror(reader) != 0 || fclose(writer) != 0 ||
        fseek(reader, 0, 0) != 0)
    {
        return 34;
    }
    const int exact = fread(bytes, 1, sizeof(bytes), reader) == 1 && bytes[0] == 0x80;
    return fclose(reader) == 0 && exact ? 0 : 29;
}

static int check_standard_streams(const char* path, const char* redirected_path)
{
    GuestStream* const in = __stdinp;
    GuestStream* const out = __stdoutp;
    GuestStream** const input_slot = dlsym((void*)-2L, "__stdinp");
    GuestStream** const output_slot = dlsym((void*)-2L, "__stdoutp");
    if (!in || !out || in == out || in == __stderrp || out == __stderrp ||
        input_slot != &__stdinp || output_slot != &__stdoutp || in->flags != 4 || out->flags != 8 ||
        in->descriptor != 0 || out->descriptor != 1 || in->cookie != in || out->cookie != out ||
        in->read_fd != __stderrp->read_fd || out->write_fd != __stderrp->write_fd)
    {
        return 41;
    }
    GuestStream* const writer = fopen(redirected_path, "wb");
    GuestStream* const reader = fopen(redirected_path, "rb");
    if (!writer || !reader)
    {
        return 51;
    }
    *output_slot = writer;
    *input_slot = reader;
    const int reassigned = __stdoutp == writer && __stdinp == reader && fileno(in) == 0 &&
                           fileno(out) == 1 && fprintf(__stdoutp, "%s", "R") == 1 &&
                           fflush(__stdoutp) == 0 && getc(__stdinp) == 'R';
    *output_slot = out;
    *input_slot = in;
    if (fclose(writer) || fclose(reader) || !reassigned || __stdinp != in || __stdoutp != out ||
        getc(in) != 'A' || in->read_space < 2 || !in->next || ftello(in) != 1)
    {
        return 42;
    }
    flockfile(in);
    --in->read_space;
    const int byte = *in->next++;
    const int pushed = ungetc(0x1fe, in);
    funlockfile(in);
    char* line = 0;
    unsigned long capacity = 0;
    if (byte != 0xff || pushed != 0xfe || getline(&line, &capacity, in) != 2 ||
        __builtin_memcmp(line, "\xfe\n", 3) || ftello(in) != 3 ||
        getline(&line, &capacity, in) != 4 || __builtin_memcmp(line, "last", 5) || getc(in) != -1 ||
        !feof(in) || !(in->flags & 0x20) || ferror(in))
    {
        return 43;
    }
    free(line);
    line = 0;
    capacity = 99;
    if (getline(&line, &capacity, in) != -1 || !line || !capacity || *line || !feof(in) ||
        getline(0, &capacity, in) != -1 || *__error() != 22 || !ferror(in))
    {
        return 49;
    }
    free(line);
    clearerr(in);
    if (ungetc('Z', in) != 'Z' || feof(in) || getc(in) != 'Z' || getc(in) != -1 ||
        fseeko(in, -2, 1) || feof(in) || getc(in) != 's' || fflush(in) || in->read_space != 0 ||
        in->seek_fd(in, 0, 1) != 6 || getc(in) != 't')
    {
        return 44;
    }
    if (fseeko(in, 0, 0) || getc(in) != 'A' || ungetc('Y', in) != 'Y' || ungetc('X', in) != 'X' ||
        getc(in) != 'X' || getc(in) != 'Y' || getc(in) != 0xff || ftello(in) != 2 || fflush(0) ||
        in->seek_fd(in, 0, 1) != 2)
    {
        return 50;
    }
    GuestStream* const observer = fopen(path, "rb");
    if (!observer || ftell(out) != 0 || fprintf(out, "%c:%d", 'A', 1) != 3 ||
        out->write_space < 1 || out->next != out->buffer.base + 3)
    {
        return 45;
    }
    flockfile(out);
    flockfile(out);
    --out->write_space;
    *out->next++ = 0xff;
    const int written = fwrite("B", 1, 1, out) == 1 && ftello(out) == 5;
    funlockfile(out);
    funlockfile(out);
    char bytes[8];
    if (!written || fread(bytes, 1, 1, observer) || !feof(observer) || fflush(0) ||
        fseek(observer, 0, 0) || fread(bytes, 1, sizeof(bytes), observer) != 5 ||
        __builtin_memcmp(bytes,
                         "A:1\xff"
                         "B",
                         5) ||
        fclose(observer))
    {
        return 46;
    }
    if (putc('x', in) != -1 || *__error() != 9 || !ferror(in) || getc(out) != -1 ||
        *__error() != 9 || !ferror(out))
    {
        return 47;
    }
    clearerr(in);
    clearerr(out);
    return putc('!', out) == '!' ? 0 : 48; // Visible on normal process exit.
}

int main(int argc, char** argv)
{
    GuestStream** const slot = dlsym((void*)-2L, "__stderrp"); // Darwin RTLD_DEFAULT
    if (!slot || (unsigned long)slot % _Alignof(GuestStream*) != 0 || slot != &__stderrp)
    {
        return 30;
    }
    GuestStream* const stream = __stderrp;
    int* const guest_errno = __error();
    if (argc != 4 || !guest_errno || !stream ||
        (unsigned long)stream % _Alignof(GuestStream) != 0 || stream->flags != 0x0a ||
        stream->descriptor != 2)
    {
        return 10;
    }
    if (fileno(stream) != 2)
    {
        return 11;
    }
    if (strcmp(argv[2], "callbacks") == 0)
    {
        return check_callbacks(stream, guest_errno);
    }
    if (strcmp(argv[2], "streams") == 0)
    {
        return check_standard_streams(argv[1], argv[3]);
    }
    const int reassignment = check_reassignment(slot, stream, argv[3]);
    if (reassignment != 0)
    {
        return reassignment;
    }
    const int output = check_output(stream, argv[1], guest_errno);
    if (output != 0)
    {
        return output;
    }

    if (close(2) != 0 || !stderr_error_is(stream, 0) || stream->descriptor != 2)
    {
        return 18;
    }
    *guest_errno = 0;
    if (strcmp(argv[2], "fwrite") == 0)
    {
        if (fwrite(payload, 2, 3, stream) != 0)
        {
            return 19;
        }
    }
    else if (strcmp(argv[2], "fputc") != 0 || fputc('X', stream) != -1)
    {
        return 20;
    }
    if (*guest_errno != 9 || !stderr_error_is(stream, 1))
    {
        return 21;
    }
    clearerr(stream);
    if (!stderr_error_is(stream, 0))
    {
        return 31;
    }
    *guest_errno = 0;
    if (fclose(stream) != -1 || *guest_errno != 9)
    {
        return 32;
    }
    return __stderrp == stream && stream->flags == 0 && stream->descriptor == -1 ? 0 : 33;
}
