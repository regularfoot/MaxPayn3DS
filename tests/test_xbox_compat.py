"""Optional regression check using a local extracted Xbox disc. No fixtures shipped."""
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))


def verify(disc):
    from pack_animation_timing import action_ids_from_disc, transition_data, LAYOUTS
    from xbox_disc import identify
    from xbe_layout import sections

    exe = disc / 'default.xbe'
    original = exe.read_bytes()
    name, _ = identify(original)
    ids = action_ids_from_disc(disc)
    expected = transition_data(exe, ids)
    check = unittest.TestCase()
    ctor = LAYOUTS[name][0]
    offset, = [start + ctor - va for va, start, size in sections(original) if va <= ctor < va + size]
    with TemporaryDirectory() as tmp:
        variant = Path(tmp) / 'default.xbe'
        data = bytearray(original)
        data[8] ^= 1  # Header-only change invalidates the whole-file fingerprint.
        variant.write_bytes(data)
        check.assertEqual(identify(data)[0], 'compatible')
        check.assertEqual(transition_data(variant, ids), expected)

        # Move the executable sections together, preserving relative calls.
        base = struct.unpack_from('<I', data, 0x104)[0]
        count, table = struct.unpack_from('<II', data, 0x11c)
        for index in range(count):
            entry = table - base + index * 56
            flags, va = struct.unpack_from('<II', data, entry)
            if flags & 4:
                struct.pack_into('<I', data, entry + 4, va + 0x1000)
        variant.write_bytes(data)
        check.assertEqual(transition_data(variant, ids), expected)

        # Unknown instruction, helper, config or getter target must fail.
        for delta in (0x100, -0x300, 0x231, 0x236):
            bad = data.copy()
            bad[offset + delta] ^= 1
            with check.assertRaisesRegex(ValueError, 'Unsupported default.xbe'):
                identify(bad)
    print(name, 'header variant, relocated code and four negative tests passed')


if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit('Pass one or both verified extracted Xbox disc directories')
    for path in sys.argv[1:]:
        verify(Path(path))
