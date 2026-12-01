"""Portable builder regressions; no retail game data or console SDK required."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'scripts'))
from build_image import pack_3dsx
from bundle_builder_code import source_hash
from campaign_romfs import Rom
from install_game import source_image


class BuilderTests(unittest.TestCase):
    def test_self_contained_image_and_determinism(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            original = folder/'source'; original.write_bytes(bytes(range(256))*1000)
            empty = folder/'empty'; empty.touch()
            engine = ROOT/'installer/code/en/engine.bin'
            files = {'campaign/a/file': original, 'campaign/тест/空': empty, 'language.txt': original}
            output = folder/'game.3dsx'; pack_3dsx(files, output, engine)
            data = output.read_bytes()
            prefix = bytearray(engine.read_bytes())
            offset, = struct.unpack_from('<I', data, 40)
            struct.pack_into('<I', prefix, 40, offset)
            self.assertEqual(data[:len(prefix)], prefix)
            self.assertEqual(offset % 16, 0)
            with output.open('rb') as src:
                rom = Rom(src); self.assertEqual(set(rom.index), set(files))
                for name, source in files.items():
                    pos, size = rom.index[name]; src.seek(pos)
                    self.assertEqual(src.read(size), source.read_bytes())
            pack_3dsx(dict(reversed(list(files.items()))), output, engine)
            self.assertEqual(output.read_bytes(), data)
            self.assertFalse(output.with_suffix('.3dsx.partial').exists())

    def test_failed_build_preserves_previous_game(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch); output = folder/'game.3dsx'; output.write_bytes(b'previous')
            source = folder/'source'; source.write_bytes(b'x')
            for name in ('../escape', '/absolute', 'x/../y', 'x//y', 'C:/x', 'x\\y'):
                with self.subTest(name=name), self.assertRaises(ValueError):
                    pack_3dsx({name: source}, output, ROOT/'installer/code/en/engine.bin')
                self.assertEqual(output.read_bytes(), b'previous')
                self.assertFalse(output.with_suffix('.3dsx.partial').exists())
            with self.assertRaises(FileNotFoundError):
                pack_3dsx({'missing': folder/'absent'}, output, ROOT/'installer/code/en/engine.bin')
            self.assertEqual(output.read_bytes(), b'previous')

    def test_code_inputs_match_sources_and_have_no_game_data(self):
        manifest = json.loads((ROOT/'installer/code.json').read_text())
        self.assertEqual(manifest['builder_format'], 1)
        self.assertEqual(manifest['source_sha256'], source_hash(ROOT))
        self.assertEqual(manifest['version'], (ROOT/'VERSION').read_text().strip())
        for locale in ('en', 'ru'):
            for name, expected in manifest['languages'][locale]['files'].items():
                data = (ROOT/'installer/code'/locale/name).read_bytes()
                self.assertEqual(hashlib.sha256(data).hexdigest(), expected)
                if name == 'engine.bin':
                    self.assertEqual(data[:4], b'3DSX')
                    self.assertEqual(struct.unpack_from('<I', data, 40)[0], 0)
                    self.assertLess(len(data), 2 << 20)

    def test_rejects_embedded_game_as_code_input(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch); engine = folder/'code'
            data = bytearray((ROOT/'installer/code/en/engine.bin').read_bytes())
            struct.pack_into('<I', data, 40, len(data)); engine.write_bytes(data)
            with self.assertRaisesRegex(ValueError, 'embedded game data'):
                pack_3dsx({}, folder/'game.3dsx', engine)

    def test_source_fingerprint_accepts_windows_line_endings(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch); native = folder/'source/native'; native.mkdir(parents=True)
            for source in (ROOT/'source/native').iterdir():
                if source.suffix in ('.c', '.h', '.pica'):
                    (native/source.name).write_bytes(source.read_bytes().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n'))
            self.assertEqual(source_hash(folder), source_hash(ROOT))

    def test_image_selection(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            with self.assertRaises(ValueError): source_image(folder)
            image = folder/'MAX_PAYNE.ISO'; image.touch()
            self.assertEqual(source_image(folder), image)
            (folder/'max_payne.mdf').touch()
            with self.assertRaises(ValueError): source_image(folder)

    def test_portable_movie_frames_and_audio(self):
        import imageio_ffmpeg
        import os
        import shutil
        from lz4.block import decompress
        from pack_campaign_movies import pack
        with TemporaryDirectory() as scratch:
            folder = Path(scratch); source = folder/'sample.mkv'; output = folder/'sample.mpv'
            binary = folder/('ffmpeg.exe' if os.name == 'nt' else 'ffmpeg')
            shutil.copyfile(imageio_ffmpeg.get_ffmpeg_exe(), binary); binary.chmod(0o755)
            env = os.environ.get('PATH', '')
            os.environ['PATH'] = str(folder)+os.pathsep+env
            try:
                subprocess.run([binary, '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=400x240:r=15',
                                '-f', 'lavfi', '-i', 'sine=frequency=440:sample_rate=22050',
                                '-t', '1', '-c:v', 'ffv1', '-c:a', 'pcm_s16le', source], check=True)
                pack(source, output)
            finally: os.environ['PATH'] = env
            with output.open('rb') as src:
                tag, rate, count = struct.unpack('<4sII', src.read(12))
                self.assertEqual((tag, rate, count), (b'MPV1', 15, 15))
                for _ in range(count):
                    size, = struct.unpack('<I', src.read(4))
                    frame = decompress(src.read(size), uncompressed_size=400*240*2)
                    self.assertEqual(len(frame), 400*240*2)
                    self.assertEqual(len(set(struct.iter_unpack('<H', frame))), 1)
                    self.assertTrue(any(src.read(2940)))
                self.assertEqual(src.read(), b'')


if __name__ == '__main__': unittest.main()
