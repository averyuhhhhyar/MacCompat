// SPDX-License-Identifier: GPL-3.0-or-later
#include <sqlite3.h>

extern int memcmp(const void*, const void*, __SIZE_TYPE__);
extern int strcmp(const char*, const char*);
extern int printf(const char*, ...);

#define CHECK(expr)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(expr))                                                                               \
        {                                                                                          \
            printf("failed at line %d: %s\n", __LINE__, #expr);                                    \
            return 2;                                                                              \
        }                                                                                          \
    } while (0)

static char borrowed[] = "borrowed";
static void* released;
static int releases;

static void release_binding(void* ptr)
{
    released = ptr;
    ++releases;
}

static int abort_row(void* context, int columns, char** values, char** names)
{
    int* count = context;
    if (columns == 1 && values[0] && strcmp(values[0], "23") == 0 &&
        strcmp(names[0], "number") == 0)
    {
        ++*count;
    }
    return 1;
}

static int statement_lifetime(sqlite3* db)
{
    sqlite3_stmt* insert = 0;
    CHECK(sqlite3_exec(db, "CREATE TABLE items(label TEXT NOT NULL)", 0, 0, 0) == SQLITE_OK);
    CHECK(sqlite3_prepare_v2(db, "INSERT INTO items VALUES (?1)", -1, &insert, 0) == SQLITE_OK);
    CHECK(sqlite3_close(db) == SQLITE_BUSY);

    const char expected[] = "A\0\xc3\xa9";
    char transient[] = "A\0\xc3\xa9";
    CHECK(sqlite3_bind_text(insert, 2, "invalid index", -1, SQLITE_STATIC) == SQLITE_RANGE);
    CHECK(sqlite3_bind_text(insert, 1, transient, sizeof(transient) - 1, SQLITE_TRANSIENT) ==
          SQLITE_OK);
    transient[0] = 'Z';
    CHECK(sqlite3_step(insert) == SQLITE_DONE);
    CHECK(sqlite3_reset(insert) == SQLITE_OK);
    CHECK(sqlite3_step(insert) == SQLITE_DONE);
    CHECK(sqlite3_reset(insert) == SQLITE_OK);

    static const char literal[] = "static";
    CHECK(sqlite3_bind_text(insert, 1, literal, -1, SQLITE_STATIC) == SQLITE_OK);
    CHECK(sqlite3_step(insert) == SQLITE_DONE);
    CHECK(sqlite3_reset(insert) == SQLITE_OK);

    releases = 0;
    CHECK(sqlite3_bind_text(insert, 1, borrowed, sizeof(borrowed) - 1, release_binding) ==
          SQLITE_OK);
    CHECK(sqlite3_step(insert) == SQLITE_DONE);
    CHECK(sqlite3_reset(insert) == SQLITE_OK);
    CHECK(sqlite3_finalize(insert) == SQLITE_OK);
    CHECK(releases == 1 && released == borrowed);

    sqlite3_stmt* query = 0;
    const char* tail = 0;
    CHECK(sqlite3_prepare_v2(db, "SELECT rowid,label,NULL FROM items ORDER BY rowid;tail", -1,
                             &query, &tail) == SQLITE_OK);
    CHECK(tail && strcmp(tail, "tail") == 0);
    const char* const rows[] = {expected, expected, literal, borrowed};
    const int sizes[] = {sizeof(expected), sizeof(expected), sizeof(literal), sizeof(borrowed)};
    for (int i = 0; i < 4; ++i)
    {
        CHECK(sqlite3_step(query) == SQLITE_ROW);
        CHECK(sqlite3_column_type(query, 0) == SQLITE_INTEGER &&
              sqlite3_column_int(query, 0) == i + 1);
        CHECK(sqlite3_column_type(query, 1) == SQLITE_TEXT);
        const unsigned char* text = sqlite3_column_text(query, 1);
        CHECK(sqlite3_column_bytes(query, 1) == sizes[i] - 1);
        CHECK(text && memcmp(text, rows[i], sizes[i]) == 0);
        CHECK(sqlite3_column_type(query, 2) == SQLITE_NULL && !sqlite3_column_text(query, 2));
    }
    CHECK(sqlite3_step(query) == SQLITE_DONE);
    CHECK(sqlite3_finalize(query) == SQLITE_OK);
    return 0;
}

static int errors(sqlite3* db)
{
    sqlite3_stmt* stmt = 0;
    CHECK(sqlite3_prepare_v2(db, "SELECT FROM", -1, &stmt, 0) == SQLITE_ERROR);
    CHECK(!stmt && sqlite3_errmsg(db) && *sqlite3_errmsg(db));
    CHECK(sqlite3_prepare_v2(db, "INSERT INTO items VALUES (NULL)", -1, &stmt, 0) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_CONSTRAINT);
    CHECK(sqlite3_finalize(stmt) == SQLITE_CONSTRAINT);

    int callbacks = 0;
    char* message = 0;
    CHECK(sqlite3_exec(db, "SELECT 23 AS number", abort_row, &callbacks, &message) == SQLITE_ABORT);
    CHECK(callbacks == 1 && message && *message);
    sqlite3_free(message);
    return 0;
}

static int reopen_readonly(const char* path)
{
    sqlite3* db = 0;
    CHECK(sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, 0) == SQLITE_OK);
    CHECK(sqlite3_exec(db,
                       "CREATE TABLE tags(k TEXT, v INTEGER); INSERT INTO tags VALUES ('kit',42)",
                       0, 0, 0) == SQLITE_OK);
    CHECK(sqlite3_close(db) == SQLITE_OK);

    CHECK(sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX, 0) == SQLITE_OK);
    sqlite3_stmt* stmt = 0;
    CHECK(sqlite3_prepare_v2(db, "SELECT v FROM tags WHERE k=?1", -1, &stmt, 0) == SQLITE_OK);
    CHECK(sqlite3_bind_text(stmt, 1, "kit", -1, SQLITE_TRANSIENT) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0) == 42);
    CHECK(sqlite3_step(stmt) == SQLITE_DONE);
    CHECK(sqlite3_finalize(stmt) == SQLITE_OK);
    CHECK(sqlite3_exec(db, "DELETE FROM tags", 0, 0, 0) == SQLITE_READONLY);
    CHECK(sqlite3_close(db) == SQLITE_OK);
    return 0;
}

int main(int argc, char** argv)
{
    CHECK(argc == 2 && reopen_readonly(argv[1]) == 0);
    sqlite3* failed = 0;
    CHECK(sqlite3_open_v2(":memory:", &failed, SQLITE_OPEN_READWRITE, "no-such-fixture-vfs") ==
          SQLITE_ERROR);
    CHECK(failed && sqlite3_errmsg(failed) && *sqlite3_errmsg(failed));
    CHECK(sqlite3_close(failed) == SQLITE_OK);
    for (int i = 0; i < 32; ++i)
    {
        sqlite3* db = 0;
        CHECK(sqlite3_open_v2(":memory:", &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, 0) ==
              SQLITE_OK);
        CHECK(statement_lifetime(db) == 0);
        CHECK(errors(db) == 0);
        CHECK(sqlite3_close(db) == SQLITE_OK);
    }
    return 73;
}
