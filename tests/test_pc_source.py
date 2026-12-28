"""Checks for reading a Windows copy. No game data required."""
import io
import mmap
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'scripts'))
import install_game
import pc_disc
import pc_executable
import rps_layers
from dade.maxpayne import ras
from pack_native import member


def picture(color, kind='PNG', mode='RGB'):
    out = io.BytesIO()
    Image.new(mode, (8, 4), color).save(out, kind)
    return out.getvalue()


def text(value):
    return b'\x0d\x14'+bytes([len(value)])+value.encode()


class WindowsCopyTests(unittest.TestCase):
    def test_archive_round_trip(self):
        files = [pc_disc.Stored('data/a/one.txt', 3, b'one'), pc_disc.Stored('data/b/two.bin', 300, bytes(range(100))*3),
                 pc_disc.Stored('data/a/empty.h', 0, b'')]
        with TemporaryDirectory() as tmp:
            path = Path(tmp)/'x.ras'
            pc_disc.write_archive(path, files)
            self.assertTrue(ras.is_intact(path.read_bytes()))
            for file in files:
                self.assertEqual(member(path, file.path), file.data)

    def test_layout_combines_masks_and_unpacks_sounds(self):
        with TemporaryDirectory() as tmp:
            game, out = Path(tmp)/'game', Path(tmp)/'out'
            game.mkdir()
            pictures = {'data/hud/icon.jpg': picture((200, 0, 0)), 'data/hud/icon_alpha.pcx': picture(77, 'PCX', 'L'),
                        'data/database/decals/bitmaps/hole.jpg': picture((1, 2, 3)),
                        'data/database/characters.h': b'#define A 1', 'data/database/sounds/a/B.wav': b'RIFF'}
            for name in pc_disc.ARCHIVES:
                content = pictures if name == 'x_data' else {}
                pc_disc.write_archive(game/(name+'.ras'), [pc_disc.Stored(k, len(v), v) for k, v in content.items()])
            (game/'maxpayne.exe').write_bytes(b'MZ')
            before = {p.name: p.read_bytes() for p in game.iterdir()}
            pc_disc.prepare(game, out)
            self.assertEqual(before, {p.name: p.read_bytes() for p in game.iterdir()})
            icon = Image.open(io.BytesIO(member(out/'x_data.ras', 'data/hud/icon.dds')))
            self.assertEqual((icon.mode, icon.getchannel('A').getextrema()), ('RGBA', (77, 77)))
            self.assertEqual(member(out/'x_headers.ras', 'data/database/characters.h'), b'#define A 1')
            self.assertEqual((out/'data/database/sounds/a/b.wav').read_bytes(), b'RIFF')
            with (out/'x_data.ras').open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
                names = {e.path for e in ras.read_directory(data).entries}
            self.assertNotIn('data/database/decals/bitmaps/hole.dds', names)

    def test_particle_pictures(self):
        data = picture((9, 9, 9))
        head = b'\x14\x60\x14\x05'
        raw = head+text('A.JPG')+b'\x13'+struct.pack('<H', len(data))+data+text('a.jpg')+b'\x14\x00'
        values, images = rps_layers.read_values(raw)
        self.assertEqual(values, [96, 5, 'A.JPG', len(data), 8, 4, 'a.jpg', 0, 8, 4])
        self.assertEqual(images, {'a.jpg': data})
        with self.assertRaises(ValueError):
            rps_layers.read_values(head+text('a.jpg')+b'\x14\x09'+b'short')

    def test_unreadable_executable(self):
        with self.assertRaisesRegex(ValueError, '32-bit Windows'):
            pc_executable.constructor(b'not a program')

    def test_folder_beside_installer(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/'other').mkdir()
            self.assertIsNone(install_game.source_folder(root))
            for name in ('Max Payne', 'copy'):
                (root/name).mkdir()
                for file in install_game.PC_FILES:
                    (root/name/file).touch()
                if name == 'Max Payne':
                    self.assertEqual(install_game.source_folder(root), root/name)
            with self.assertRaisesRegex(ValueError, 'Several'):
                install_game.source_folder(root)


if __name__ == '__main__':
    unittest.main()
