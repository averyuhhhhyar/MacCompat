// SPDX-License-Identifier: GPL-3.0-or-later
@_cdecl("measureInteger")
public func measureInteger(_ value: Int32) -> Int32 {
    return Int32(String(value).utf8.count)
}
