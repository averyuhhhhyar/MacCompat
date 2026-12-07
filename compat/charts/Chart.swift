// SPDX-License-Identifier: GPL-3.0-or-later

public struct ScaleType {
    private enum Kind { case linear, logarithmic }
    private let kind: Kind

    public static var linear: Self { Self(kind: .linear) }
    public static var log: Self { Self(kind: .logarithmic) }
}

public protocol ChartContent {
    associatedtype Body: ChartContent
    @ChartContentBuilder var body: Body { get }
    static func _layoutChartContent(_ content: Self, _ inputs: _ChartContentLayoutInputs)
    static func _renderChartContent(_ content: Self, _ inputs: _ChartContentRenderInputs) -> _ChartContentRenderOutputs
}

// Reserved for the rendering ABI. Construction does not consume or produce these values.
public struct _ChartContentLayoutInputs {}
public struct _ChartContentRenderInputs {}
public struct _ChartContentRenderOutputs {}

extension ChartContent {
    public static func _layoutChartContent(_ content: Self, _ inputs: _ChartContentLayoutInputs) {
        fatalError("Charts: chart layout is unsupported")
    }

    public static func _renderChartContent(_ content: Self, _ inputs: _ChartContentRenderInputs) -> _ChartContentRenderOutputs {
        fatalError("Charts: chart rendering is unsupported")
    }
}

extension Never: ChartContent {
    public var body: Never { return fatalError("Never has no chart content") }
}

@usableFromInline
@frozen internal struct BuilderEmpty: ChartContent {
    @usableFromInline init() {}

    @usableFromInline var body: Never {
        return fatalError("Charts: empty chart content has no body")
    }
}

@resultBuilder public struct ChartContentBuilder {
    @_alwaysEmitIntoClient public static func buildBlock() -> some ChartContent {
        BuilderEmpty()
    }

    @_alwaysEmitIntoClient public static func buildBlock<T: ChartContent>(_ content: T) -> T {
        content
    }

    @_alwaysEmitIntoClient public static func buildPartialBlock<T: ChartContent>(first content: T) -> T {
        content
    }
}

public struct Chart<Content: ChartContent> {
    private let content: Content

    public init(@ChartContentBuilder content: () -> Content) {
        self.content = content()
    }
}
