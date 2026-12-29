"""Package a code-only HOME Menu title when refreshing installer binaries."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def build_mini(root, locale):
    home = root/'installer/home'
    elf = root/f'build/mini-{locale}/maxpayne-native.elf'
    output = root/'installer/code'/locale/f'MaxPayn3DS-Mini-{locale.upper()}.cia'
    major, minor, patch = map(int, (root/'VERSION').read_text().strip().split('.'))
    if not (0 <= major < 64 and 0 <= minor < 64 and 0 <= patch < 16):
        raise ValueError('Version exceeds CIA version fields')
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        result = Path(temp)/'mini.cia'
        subprocess.run([os.environ.get('MAKEROM', 'makerom'), '-f', 'cia', '-o', result,
                        '-rsf', home/'mini.rsf', '-elf', elf, '-icon', home/'icon.icn',
                        '-banner', home/'banner.bnr', f'-DREMASTER={major*64+minor}',
                        '-micro', str(patch)], check=True)
        verify_package(result, home)
        result.replace(output)
    return output


def verify_package(result, home):
    """Check the single-content package before replacing an earlier build."""
    with result.open('rb') as f:
        header = f.read(32)
        length = struct.unpack_from('<Q', header, 24)[0]
        offset = sum((struct.unpack_from('<I', header, i)[0] + 63) & ~63
                     for i in (0, 8, 12, 16))
        if length < 512 or offset + length > result.stat().st_size:
            raise ValueError('Invalid CIA content size')
        f.seek(offset)
        ncch = f.read(512)
        expected_id = 0x000400000D5A7200
        if ncch[256:260] != b'NCCH' or struct.unpack_from('<Q', ncch, 0x118)[0] != expected_id:
            raise ValueError('Invalid application header or title ID')
        # Check the final exheader, since makerom adjusts the RSF priority.
        if struct.unpack_from('<I', ncch, 0x180)[0] != 0x400:
            raise ValueError('Invalid application exheader size')
        f.seek(offset + 0x200 + 0x200 + 0x0f)  # NCCH header, SCI, ACI priority
        if f.read(1) != bytes([0x30]):
            raise ValueError('Invalid main thread priority in CIA (expected 48)')
        # Kernel flags: bit 13 lets a New 3DS application start threads on core 2.
        f.seek(offset + 0x200 + 0x200 + 0x170)
        flags = [c for c in struct.unpack('<28I', f.read(112)) if c >> 23 == 0x1fe]
        if len(flags) != 1 or not flags[0] & 0x2000:
            raise ValueError('CIA may not use core 2')
        exefs = offset + 512 * struct.unpack_from('<I', ncch, 0x1a0)[0]
        f.seek(exefs)
        table = f.read(160)
        entries = {name.rstrip(b'\0'): (start, size) for name, start, size
                   in struct.iter_unpack('<8sII', table)}
        if not entries.get(b'.code', (0, 0))[1]:
            raise ValueError('Missing application code')
        for key, filename in ((b'icon', 'icon.icn'), (b'banner', 'banner.bnr')):
            start, size = entries.get(key, (0, 0))
            f.seek(exefs + 512 + start)
            if size != (home / filename).stat().st_size or f.read(size) != (home / filename).read_bytes():
                raise ValueError('Embedded asset mismatch: ' + filename)
        rom, size = struct.unpack_from('<II', ncch, 0x1b0)
        if rom or size:
            raise ValueError('Unexpected embedded RomFS in Mini CIA')
