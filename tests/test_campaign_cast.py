"""Verify campaign actor bodies, optionally comparing an older packed cast directory."""
import argparse
from pathlib import Path
import struct


def body(path):
    data = path.read_bytes()
    tag, points, corners, indices, materials, bones, clips, socket = struct.unpack_from('<4s7I', data)
    assert tag == b'MAX5' and not clips and socket < bones, path
    ends = struct.unpack_from('<8I', data, 32)
    mask = data[64:64 + bones]
    parts = data[64 + bones:64 + bones + materials]
    offset = 64 + bones + materials
    textures = []
    for part in parts:
        w, h, fmt, levels, _, _ = struct.unpack_from('<HH4B', data, offset)
        stride = {0: 4, 1: 3, 3: 2, 4: 2}[fmt]
        size = 8 + sum((w >> i) * (h >> i) * stride for i in range(levels + 1))
        if not part:
            textures.append(data[offset:offset + size])
        offset += size
    skin = data[offset:offset + 28 * ends[0]]
    offset += 28 * points
    uv = data[offset:offset + 12 * ends[1]]
    offset += 12 * corners
    batches = []
    total = 0
    for part in parts:
        count, = struct.unpack_from('<I', data, offset)
        offset += 4
        if not part:
            batch = data[offset:offset + 2 * count]
            assert all(i < ends[1] for (i,) in struct.iter_unpack('<H', batch)), path
            batches.append(batch)
        offset += 2 * count
        total += count
    assert total == indices and offset == len(data), path
    body_only = not any(parts) and ends[:2] == (points, corners) and ends == ends[:2] * 4
    return body_only, (socket, mask, textures, skin, uv, batches)


def check(cast, reference=None):
    paths = sorted(cast.glob('*.actor'))
    assert len(paths) == 47, cast
    if reference:
        assert {p.name for p in paths} == {p.name for p in reference.glob('*.actor')}
    for path in paths:
        body_only, content = body(path)
        assert body_only, path
        if reference:
            assert content == body(reference / path.name)[1], path
    print(f'{len(paths)} campaign body meshes verified')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cast', type=Path)
    parser.add_argument('--reference', type=Path)
    args = parser.parse_args()
    check(args.cast, args.reference)
