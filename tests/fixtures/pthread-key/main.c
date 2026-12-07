// SPDX-License-Identifier: GPL-3.0-or-later

// Darling libpthread a19a89d, include/sys/_pthread/_pthread_types.h (Intel LP64).
typedef unsigned long pthread_key_t;
_Static_assert(sizeof(pthread_key_t) == 8, "Intel pthread_key_t");
extern int pthread_key_create(pthread_key_t*, void (*destructor)(void*));
extern int pthread_setspecific(pthread_key_t, const void*);
extern void* pthread_getspecific(pthread_key_t);
extern int pthread_key_delete(pthread_key_t);
extern int* __error(void);
extern void run_workers(int (*prepare)(int), int (*replace_key)(void), int (*finish)(int));
extern int exiting_worker(void);

#define REQUIRE(check)                                                                             \
    do                                                                                             \
    {                                                                                              \
        if (!(check))                                                                              \
        {                                                                                          \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

enum
{
    first_dynamic_key = 256,
    end_dynamic_keys = 768,
    darwin_eagain = 35,
    darwin_einval = 22
};

static pthread_key_t shared_key;
static pthread_key_t cleared_key, deleted_key, replacement_key, no_destructor_key;
static char main_value, suppressed_value;
static const char markers[2][6] = {"ABCD!", "abcd?"};
static char observed[2][4];
static int calls[2];
static _Atomic int callback_error;
static _Thread_local int tlv_marker = -1;

static int initial_marker(int index)
{
    return 100 * (index + 1);
}

static int record_destructor(void* value)
{
    const int index = exiting_worker();
    REQUIRE(index == 0 || index == 1);
    const int pass = calls[index]++;
    REQUIRE(pass < 4);
    REQUIRE(value == &markers[index][pass]);
    REQUIRE(tlv_marker == initial_marker(index) + pass);
    REQUIRE(pthread_getspecific(shared_key) == 0);
    observed[index][pass] = *(const char*)value;
    ++tlv_marker;
    // Leave a fifth value installed on the last pass: the four-pass cap must stop cleanup.
    REQUIRE(pthread_setspecific(shared_key, &markers[index][pass + 1]) == 0);
    return 0;
}

static void destroy(void* value)
{
    const int error = record_destructor(value);
    if (error != 0)
    {
        callback_error = error;
    }
}

static int prepare(int index)
{
    REQUIRE(tlv_marker == -1);
    tlv_marker = initial_marker(index);
    REQUIRE(pthread_getspecific(shared_key) == 0);
    REQUIRE(pthread_setspecific(shared_key, &markers[index][0]) == 0);
    REQUIRE(pthread_setspecific(cleared_key, &suppressed_value) == 0);
    REQUIRE(pthread_getspecific(cleared_key) == &suppressed_value);
    REQUIRE(pthread_setspecific(cleared_key, 0) == 0);
    REQUIRE(pthread_setspecific(deleted_key, &suppressed_value) == 0);
    REQUIRE(pthread_getspecific(deleted_key) == &suppressed_value);
    REQUIRE(pthread_setspecific(no_destructor_key, &suppressed_value) == 0);
    return 0;
}

static int replace_key(void)
{
    REQUIRE(pthread_getspecific(shared_key) == &main_value);
    REQUIRE(pthread_key_delete(deleted_key) == 0);
    REQUIRE(pthread_setspecific(deleted_key, &suppressed_value) == darwin_einval);
    REQUIRE(pthread_key_delete(deleted_key) == darwin_einval);
    // Reuse both the numeric key and the exact guest destructor address.
    REQUIRE(pthread_key_create(&replacement_key, destroy) == 0);
    REQUIRE(replacement_key == deleted_key);
    REQUIRE(pthread_getspecific(replacement_key) == 0);
    return 0;
}

static int finish(int index)
{
    REQUIRE(tlv_marker == initial_marker(index));
    REQUIRE(pthread_getspecific(shared_key) == &markers[index][0]);
    REQUIRE(pthread_getspecific(cleared_key) == 0);
    REQUIRE(pthread_getspecific(replacement_key) == 0);
    REQUIRE(pthread_getspecific(no_destructor_key) == &suppressed_value);
    return 0;
}

static int check_capacity(void)
{
    const unsigned long canary = 0x13572468abcdef01UL;
    int* const guest_errno = __error();
    *guest_errno = 87;
    struct
    {
        unsigned long before;
        pthread_key_t key;
        unsigned long after;
    } output = {canary, 0, ~canary};

    for (pthread_key_t expected = first_dynamic_key; expected < end_dynamic_keys; ++expected)
    {
        output.key = ~0UL;
        REQUIRE(pthread_key_create(&output.key, destroy) == 0);
        REQUIRE(output.key == expected && output.before == canary && output.after == ~canary);
    }
    output.key = canary;
    REQUIRE(pthread_key_create(&output.key, destroy) == darwin_eagain);
    REQUIRE(output.key == canary && output.before == canary && output.after == ~canary);

    // The low 32 bits name an allocated key; narrowing before validation would operate on it.
    const pthread_key_t invalid = (1UL << 32) + first_dynamic_key;
    REQUIRE(pthread_setspecific(invalid, &suppressed_value) == darwin_einval);
    REQUIRE(pthread_key_delete(invalid) == darwin_einval);
    for (pthread_key_t key = first_dynamic_key + 1; key < end_dynamic_keys; ++key)
    {
        REQUIRE(pthread_key_delete(key) == 0);
    }
    // Launch teardown discards this association without calling its guest destructor.
    REQUIRE(pthread_setspecific(first_dynamic_key, &main_value) == 0);
    REQUIRE(*guest_errno == 87);
    return 0;
}

int main(void)
{
    REQUIRE(pthread_key_create(&shared_key, destroy) == 0);
    REQUIRE(shared_key == first_dynamic_key && pthread_getspecific(shared_key) == 0);
    REQUIRE(pthread_key_create(&cleared_key, destroy) == 0);
    REQUIRE(pthread_key_create(&deleted_key, destroy) == 0);
    REQUIRE(pthread_key_create(&no_destructor_key, 0) == 0);
    REQUIRE(pthread_setspecific(shared_key, &main_value) == 0);
    REQUIRE(pthread_setspecific(deleted_key, &suppressed_value) == 0);

    run_workers(prepare, replace_key, finish);

    REQUIRE(pthread_getspecific(shared_key) == &main_value);
    REQUIRE(tlv_marker == -1);
    REQUIRE(pthread_key_delete(shared_key) == 0);
    REQUIRE(pthread_key_delete(cleared_key) == 0);
    REQUIRE(pthread_key_delete(replacement_key) == 0);
    REQUIRE(pthread_key_delete(no_destructor_key) == 0);
    if (callback_error != 0)
    {
        return callback_error;
    }
    for (int index = 0; index < 2; ++index)
    {
        REQUIRE(calls[index] == 4);
        for (int pass = 0; pass < 4; ++pass)
        {
            REQUIRE(observed[index][pass] == markers[index][pass]);
        }
    }
    const int error = check_capacity();
    if (error != 0)
    {
        return error;
    }
    return (observed[0][3] << 8) | observed[1][3];
}
