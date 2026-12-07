# SPDX-License-Identifier: GPL-3.0-or-later
"""Report or rewrite the export trie of a thin x86_64 image.

shape IMAGE NAME    print how the trie spells NAME, a prefix of another export:
                    "interior terminal" or "empty edge"
rewrite IMAGE DROP  re-encode the trie without DROP as ld64-609 and ld64-711 do
                    (MachOTrie.hpp addSymbol, on entries sorted by address)
"""
import struct
import sys


def find_trie(image):
    count, = struct.unpack_from('<I', image, 16)
    offset = 32
    for _ in range(count):
        command, size = struct.unpack_from('<II', image, offset)
        if command == 0x80000033:  # LC_DYLD_EXPORTS_TRIE
            return struct.unpack_from('<II', image, offset + 8)
        if command == 0x80000022 and struct.unpack_from('<I', image, offset + 44)[0]:
            return struct.unpack_from('<II', image, offset + 40)  # LC_DYLD_INFO_ONLY
        offset += size
    raise SystemExit('no export trie')


def uleb(data, position):
    value = shift = 0
    while True:
        byte = data[position]
        position += 1
        value |= (byte & 0x7f) << shift
        shift += 7
        if not byte & 0x80:
            return value, position


def encode_uleb(value):
    encoded = bytearray()
    while True:
        encoded.append(value & 0x7f | (0x80 if value > 0x7f else 0))
        value >>= 7
        if not value:
            return bytes(encoded)


def read(trie, offset=0, name='', via=None):
    """Yield (name, terminal payload, label of the edge taken, child labels)."""
    size, position = uleb(trie, offset)
    payload = bytes(trie[position:position + size])
    position += size + 1
    children = []
    for _ in range(trie[position - 1]):
        end = trie.index(0, position)
        child, after = uleb(trie, end + 1)
        children.append((trie[position:end].decode(), child))
        position = after
    yield name, payload, via, [label for label, _ in children]
    for label, child in children:
        yield from read(trie, child, name + label, label)


class Node:
    def __init__(self, name, payload=b''):
        self.name, self.payload, self.edges, self.offset = name, payload, [], 0

    def add(self, name, payload):
        rest = name[len(self.name):]
        for edge in self.edges:
            label, child = edge
            if rest.startswith(label):
                return child.add(name, payload)
            for length in range(len(label) - 1, 0, -1):
                if rest.startswith(label[:length]):
                    splice = Node(child.name[:len(child.name) + length - len(label)])
                    splice.edges.append([label[length:], child])
                    edge[:] = [label[:length], splice]
                    return splice.add(name, payload)
        self.edges.append([rest, Node(name, payload)])

    def path(self, name):
        yield self
        rest = name[len(self.name):]
        for label, child in self.edges:
            if rest.startswith(label):
                yield from child.path(name)
                return

    def encode(self):
        encoded = encode_uleb(len(self.payload)) + self.payload + bytes([len(self.edges)])
        for label, child in self.edges:
            encoded += label.encode() + b'\0' + encode_uleb(child.offset)
        return encoded


def shape(trie, name):
    spellings = [(via, labels) for node, payload, via, labels in read(trie)
                 if node == name and payload]
    if len(spellings) != 1:
        raise SystemExit(f'{name} is exported {len(spellings)} times')
    via, labels = spellings[0]
    return 'empty edge' if via == '' else 'interior terminal' if labels else 'leaf'


def rewrite(trie, drop):
    def address(export):
        return uleb(export[1], uleb(export[1], 0)[1])[0]

    exports = [(name, payload) for name, payload, _, _ in read(trie) if payload and name != drop]
    exports.sort(key=address)
    root = Node('')
    for name, payload in exports:
        root.add(name, payload)
    nodes = []
    for name, _ in exports:
        nodes += [node for node in root.path(name) if node not in nodes]
    for _ in range(8):  # Offsets settle once their encoded widths stop changing.
        offset = 0
        for node in nodes:
            node.offset = offset
            offset += len(node.encode())
    encoded = b''.join(node.encode() for node in nodes)
    if len(encoded) > len(trie):
        raise SystemExit(f'rewritten trie needs {len(encoded)} bytes, has {len(trie)}')
    return encoded.ljust(len(trie), b'\0')


def main():
    mode, path, name = sys.argv[1:]
    image = bytearray(open(path, 'rb').read())
    offset, size = find_trie(image)
    if mode == 'rewrite':
        image[offset:offset + size] = rewrite(image[offset:offset + size], name)
        open(path, 'wb').write(image)
    else:
        print(shape(image[offset:offset + size], name))


main()
