// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation
import UniformTypeIdentifiers

public protocol Transferable {
    associatedtype Representation: TransferRepresentation
    static var transferRepresentation: Representation { get }
}

public protocol TransferRepresentation<Item>: Sendable {
    associatedtype Item: Transferable
    associatedtype Body: TransferRepresentation
    var body: Body { get }
}

extension Never: Transferable, TransferRepresentation {
    public typealias Item = Never
    public typealias Body = Never
    public static var transferRepresentation: Never { fatalError("Never has no transferable value") }
    public var body: Never { switch self {} }
}

public struct DataRepresentation<Item: Transferable>: TransferRepresentation {
    public typealias Body = Never
    fileprivate let type: UTType
    fileprivate let export: @Sendable (Item) async throws -> Data

    public init(exportedContentType: UTType, exporting: @escaping @Sendable (Item) async throws -> Data) {
        type = exportedContentType
        export = exporting
    }
    public var body: Never { fatalError("DataRepresentation is a leaf") }
}

extension NSItemProvider {
    public func register<T: Transferable>(_ transferable: @autoclosure @escaping @Sendable () -> T) {
        guard let representation = T.transferRepresentation as? DataRepresentation<T> else {
            fatalError("CoreTransferable: unsupported transfer representation")
        }
        registerDataRepresentation(forTypeIdentifier: representation.type.identifier, visibility: .all) { completion in
            Task {
                do {
                    completion(try await representation.export(transferable()), nil)
                } catch {
                    completion(nil, error)
                }
            }
            return nil
        }
    }
}
