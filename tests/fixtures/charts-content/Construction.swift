// SPDX-License-Identifier: GPL-3.0-or-later
import Charts

private final class Token {}

private struct OwnedContent: ChartContent {
    let token: Token
    var body: Never { return fatalError("constructing a Chart must not evaluate its content's body") }
}

@ChartContentBuilder
private func emptyContent() -> some ChartContent {}

@inline(never)
private func checkedEmpty<C: ChartContent>(_ content: C) -> Bool {
    C.Body.self == Never.self && MemoryLayout<C>.size == 0
}

@inline(never)
private func makeChart<C: ChartContent>(_ make: () -> C) -> Chart<C> {
    Chart(content: make)
}

@inline(never)
private func isPresent<T>(_ value: T?) -> Bool { value != nil }

@_cdecl("check_chart_construction")
public func checkChartConstruction() -> Int32 {
    guard checkedEmpty(emptyContent()) else { return 11 }
    var calls = 0
    let empty = makeChart {
        calls += 1
        return emptyContent()
    }
    guard calls == 1 else { return 12 }
    withExtendedLifetime(empty) {}

    weak var observed: Token?
    var first: Chart<OwnedContent>? = makeChart {
        calls += 1
        let token = Token()
        observed = token
        return OwnedContent(token: token)
    }
    guard calls == 2 && observed != nil else { return 13 }
    var copy = first
    first = nil
    guard withExtendedLifetime(copy, { observed != nil }) else { return 14 }
    copy = nil
    guard observed == nil else { return 15 }

    var scale: ScaleType? = .log
    guard isPresent(scale) else { return 16 }
    scale = nil
    return isPresent(scale) ? 17 : 73
}
