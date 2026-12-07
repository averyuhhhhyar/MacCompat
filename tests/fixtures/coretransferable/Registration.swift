// SPDX-License-Identifier: GPL-3.0-or-later
import CoreTransferable
import Foundation
import UniformTypeIdentifiers

private struct Note: Transferable {
    let byte: UInt8
    static var transferRepresentation: some TransferRepresentation {
        DataRepresentation(exportedContentType: .plainText) { (note: Note) in
            if note.byte == 0xff { throw NSError(domain: "ExportProbe", code: 41) }
            return Data([0x4d, note.byte])
        }
    }
}

@inline(never)
private func makeProvider<T: Transferable>(_ item: @escaping @Sendable () -> T) -> NSItemProvider {
    let provider = NSItemProvider()
    provider.register(item())
    return provider
}

private final class Payload: @unchecked Sendable {
    private let lock = NSLock()
    private var byte: UInt8 = 0

    func set(_ value: UInt8) {
        lock.lock()
        defer { lock.unlock() }
        byte = value
    }

    func note() -> Note {
        lock.lock()
        defer { lock.unlock() }
        return Note(byte: byte)
    }
}

@_cdecl("make_registered_provider")
public func makeRegisteredProvider(_ byte: UInt8) -> UnsafeMutableRawPointer {
    let payload = Payload()
    let provider = makeProvider { payload.note() }
    // Eager evaluation would export 00 instead of the caller's byte.
    payload.set(byte)
    return Unmanaged.passRetained(provider).toOpaque()
}
