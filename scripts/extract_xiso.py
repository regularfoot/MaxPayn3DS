#!/usr/bin/env python3
"""Extract an XDVDFS image, rejecting corrupt entries and unsafe paths."""
import argparse
import struct
from pathlib import Path


MAGIC = b'MICROSOFT*XBOX*MEDIA'
SECTOR = 2048


def volume(stream, size):
    # Fast paths for plain XISOs and the usual full-disc partition offsets.
    for base in (0, 0xFD90000, 0x2080000):
        stream.seek(base + 32 * SECTOR)
        header = stream.read(SECTOR)
        if len(header) == SECTOR and header.startswith(MAGIC):
            return base, *struct.unpack_from('<II', header, 20)

    # Repacked discs may prepend padding or a video partition. Scan in
    # sector-aligned chunks, requiring both signatures and a valid root extent.
    start = 32 * SECTOR
    chunk = 4 << 20
    stream.seek(start)
    for offset in range(start, size, chunk):
        data = stream.read(chunk)
        pos = data.find(MAGIC)
        while pos >= 0:
            if pos % SECTOR == 0 and data[pos:pos + SECTOR].endswith(MAGIC) and pos + SECTOR <= len(data):
                base = offset + pos - start
                sector, length = struct.unpack_from('<II', data, pos + 20)
                if sector and length and base + sector * SECTOR + length <= size:
                    return base, sector, length
            pos = data.find(MAGIC, pos + 1)
    raise ValueError('No XDVDFS game partition found. Use an uncompressed original Xbox image '
                     'with 2048-byte sectors, not a PC disc or a compressed archive.')


def extract(image, destination):
    image_size = image.stat().st_size
    destination.mkdir(parents=True, exist_ok=True)
    count = 0
    active = set()
    with image.open('rb') as stream:
        def read(offset, size):
            if offset < 0 or size < 0 or offset + size > image_size:
                raise ValueError('Image extent outside file')
            stream.seek(offset)
            data = stream.read(size)
            if len(data) != size:
                raise ValueError('Truncated image')
            return data
        base, root_sector, root_size = volume(stream, image_size)

        def directory(sector, size, folder):
            nonlocal count
            key = (sector, size)
            if key in active:
                raise ValueError('Directory cycle')
            active.add(key)
            table = read(base + sector * 2048, size)
            visited = set()
            pending = [0] if size else []
            while pending:
                offset = pending.pop()
                if offset in visited or offset + 14 > size:
                    raise ValueError('Corrupt directory tree')
                visited.add(offset)
                left, right, start, length, flags, name_size = struct.unpack_from('<HHIIBB', table, offset)
                if offset + 14 + name_size > size or not name_size:
                    raise ValueError('Invalid filename extent')
                name = table[offset + 14:offset + 14 + name_size].decode('cp1252')
                if name in ('.', '..') or any(c in name for c in ('/', '\\', '\0', ':')):
                    raise ValueError('Unsafe filename')
                target = folder / name
                if target.is_symlink() or target.exists():
                    raise FileExistsError(target)
                if flags & 0x10:
                    target.mkdir()
                    directory(start, length, target)
                else:
                    if base + start * 2048 + length > image_size:
                        raise ValueError('File outside image')
                    stream.seek(base + start * 2048)
                    remaining = length
                    with target.open('xb') as output:
                        while remaining:
                            data = stream.read(min(1024 * 1024, remaining))
                            if not data:
                                raise ValueError('Truncated file')
                            output.write(data)
                            remaining -= len(data)
                    count += 1
                for child in (right, left):
                    if child:
                        pending.append(child * 4)
            active.remove(key)
        directory(root_sector, root_size, destination)
    print(f'Extracted {count} files into {destination}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    extract(args.image, args.destination)
