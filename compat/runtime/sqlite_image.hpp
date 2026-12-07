// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <array>

#include <sqlite3.h>

namespace logic_compat::runtime
{

inline auto sqlite_image() -> macho::HostImage
{
    // Handles and column views remain owned by this SQLite. Intel C callbacks and
    // the SQLITE_STATIC / SQLITE_TRANSIENT destructor values pass through unchanged.
    using macho::host_function;
    static const std::array symbols{
        host_function("_sqlite3_open_v2", &sqlite3_open_v2),
        host_function("_sqlite3_exec", &sqlite3_exec),
        host_function("_sqlite3_free", &sqlite3_free),
        host_function("_sqlite3_prepare_v2", &sqlite3_prepare_v2),
        host_function("_sqlite3_bind_text", &sqlite3_bind_text),
        host_function("_sqlite3_step", &sqlite3_step),
        host_function("_sqlite3_column_type", &sqlite3_column_type),
        host_function("_sqlite3_column_int", &sqlite3_column_int),
        host_function("_sqlite3_column_text", &sqlite3_column_text),
        host_function("_sqlite3_column_bytes", &sqlite3_column_bytes),
        host_function("_sqlite3_reset", &sqlite3_reset),
        host_function("_sqlite3_finalize", &sqlite3_finalize),
        host_function("_sqlite3_errmsg", &sqlite3_errmsg),
        host_function("_sqlite3_close", &sqlite3_close),
    };
    return {"/usr/lib/libsqlite3.dylib", symbols};
}

} // namespace logic_compat::runtime
