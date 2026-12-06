// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

@_cdecl("centerGuest")
public func centerGuest() -> Int32 {
    let point = UnitPoint.center
    if point.x != 0.5 { return 21 }
    if point.y != 0.5 { return 22 }
    return 73
}
