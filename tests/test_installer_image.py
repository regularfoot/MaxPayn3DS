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
from build_cia import verify_package
from build_image import pack_3dsx
from bundle_builder_code import source_hash
from campaign_romfs import Rom
from install_game import package_prepared, source_image


class BuilderTests(unittest.TestCase):
    def test_windows_character_archive_paths(self):
        import gzip
        from pathlib import PureWindowsPath
        from types import SimpleNamespace
        from unittest.mock import patch

        def export(read, encode, output, *, enemy, skin_model):
            directory, model = skin_model
            output.write_bytes(read(directory + model + '.skd'))

        members = {'data/database/skins/test.txt': b'',
                   'data/database/skins/test/outfit.skd': b'model'}
        archive = SimpleNamespace(entries=[SimpleNamespace(path=k) for k in members])
        ras = SimpleNamespace(read_directory=lambda data: archive,
                              member_bytes=lambda data, entry: members[entry.path])
        # Exercise the actual archive lookup without needing the disc or SDK.
        stubs = {'dade.maxpayne': SimpleNamespace(ras=ras),
                 'pack_player': SimpleNamespace(pack_player=export)}
        with TemporaryDirectory() as tmp, patch.dict(sys.modules, stubs):
            sys.modules.pop('pack_campaign_cast', None)
            import pack_campaign_cast as cast
            root = Path(tmp)
            (root/'x_data.ras').write_bytes(b'placeholder')
            (root/'level.json.gz').write_bytes(gzip.compress(b'{"characters":[{"character_name":"Test"}]}'))
            with patch.object(cast, 'Path', PureWindowsPath):
                cast.pack(root, root, root)
            self.assertEqual((root/'cast/test.actor').read_bytes(), b'model')

    def test_particle_sequences_and_legacy_banks(self):
        from campaign_refs import check_particle_tracks
        previews = [(0, 1, 3, 4), (64, 64, 64, 64)]
        header = struct.pack('<4sI2B80x', b'FXA1', 6, 2, 3)
        bank = header + struct.pack('<9H', 0, 5, 6, 0, 1, 2, 3, 4, 64)
        check_particle_tracks(b'', 1, previews, 2)
        check_particle_tracks(bank, 1, previews, 2)
        # A corrupt frame between the preview keys must also be rejected.
        bad = header + struct.pack('<9H', 0, 5, 6, 0, 1, 128, 3, 4, 64)
        for data in (bad, bank[:-1], bank + b'X', bank[:9] + b'\0' + bank[10:]):
            with self.assertRaises(ValueError):
                check_particle_tracks(data, 1, previews, 2)
        with self.assertRaises(ValueError):
            check_particle_tracks(bank, 1, previews[::-1], 2)

    def test_projectile_camera_reference(self):
        from campaign_refs import projectile_refs
        projectile = struct.pack('<48s32s4f4H', b'grenade', b'', *([0]*8))
        bank = (struct.pack('<4sII', b'MPB1', 1, 0) + projectile +
                struct.pack('<4sI4sI', b'DRO1', 0, b'VFX1', 1) + bytes(148) +
                struct.pack('<4sI', b'PHX1', 1))
        tail = struct.pack('<4sI4sIf4B', b'DFX1', 0, b'PHY2', 1, 0, 0, 0, 0, 0)
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            for op in (6, 7):
                cue = struct.pack('<5H64s', 0, 3, 0, op, 1, b'explosion')
                (folder/'projectiles.bin').write_bytes(bank + cue + tail)
                if op == 6:
                    self.assertEqual(list(projectile_refs(folder)), [(('camera', 'explosion'), 'grenade')])
                else:
                    with self.assertRaisesRegex(ValueError, 'Invalid projectile cue'):
                        list(projectile_refs(folder))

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

    def test_mini_home_menu_packages(self):
        for locale in ('en', 'ru'):
            cia = ROOT/'installer/code'/locale/f'MaxPayn3DS-Mini-{locale.upper()}.cia'
            verify_package(cia, ROOT/'installer/home')
            self.assertLess(cia.stat().st_size, 1 << 20)
            data = bytearray(cia.read_bytes())
            base = sum((struct.unpack_from('<I', data, i)[0]+63) & ~63 for i in (0, 8, 12, 16))
            with TemporaryDirectory() as scratch:
                bad = Path(scratch)/'bad.cia'
                data[base+0x40f] = 64  # Reproduce the broken prototype priority.
                bad.write_bytes(data)
                with self.assertRaisesRegex(ValueError, 'priority'):
                    verify_package(bad, ROOT/'installer/home')
                data[base+0x40f] = 48
                struct.pack_into('<II', data, base+0x1b0, 1, 1)
                bad.write_bytes(data)
                with self.assertRaisesRegex(ValueError, 'RomFS'):
                    verify_package(bad, ROOT/'installer/home')

    def test_mini_follows_language_on_reinstall(self):
        from unittest.mock import patch
        with TemporaryDirectory() as scratch, patch('install_game.validate_assets'):
            root = Path(scratch)
            output = root/'sd'
            native = root/'native'
            native.mkdir()
            for locale in ('en', 'ru'):
                (native/'language.txt').write_text(locale)
                package_prepared(ROOT, native, root/'empty', output, locale)
                selected = ROOT/'installer/code'/locale/f'MaxPayn3DS-Mini-{locale.upper()}.cia'
                self.assertEqual(list(output.glob('*.cia')), [output/'MaxPayn3DS-Mini.cia'])
                self.assertEqual((output/'MaxPayn3DS-Mini.cia').read_bytes(), selected.read_bytes())

    def test_each_version_has_its_folder(self):
        from unittest.mock import patch
        from campaign_romfs import Rom
        with TemporaryDirectory() as scratch, patch('install_game.validate_assets'):
            root = Path(scratch); native = root/'native'; output = root/'sd'
            native.mkdir(); (native/'language.txt').write_text('en')
            stale = output/'campaign/old.mpc'; stale.parent.mkdir(parents=True); stale.write_bytes(b'')
            for version, first in (('pc', 'part1_level1.mpc'), ('xbox', 'p1_l1-1.mpc')):
                campaign = root/first; (campaign/'cast').mkdir(parents=True); (campaign/'sounds').mkdir()
                (campaign/first).write_bytes(b'map'); (campaign/'cast/a.actor').write_bytes(b'actor')
                (campaign/'sounds/raw.wav').write_bytes(b'source'); (campaign/'b.partial').write_bytes(b'')
                package_prepared(ROOT, native, campaign, output, 'en')
                names = {f.relative_to(output/version).as_posix() for f in (output/version).rglob('*') if f.is_file()}
                self.assertEqual(names, {'basic.dat', 'campaign/'+first, 'campaign/cast/a.actor'})
                with (output/version/'basic.dat').open('rb') as f: self.assertEqual(set(Rom(f).index), {'language.txt'})
                self.assertEqual((output/'maxpayne.3dsx').read_bytes(), (ROOT/'installer/code/en/engine.bin').read_bytes())
            # The second version leaves the first one in place, and nothing else is there.
            self.assertEqual({p.name for p in output.iterdir()}, {'pc', 'xbox', 'maxpayne.3dsx', 'maxpayne.smdh', 'MaxPayn3DS-Mini.cia'})

    def test_hbl_language_and_version_match_embedded_icon(self):
        version = (ROOT/'VERSION').read_text().strip()
        for locale in ('en', 'ru'):
            code = ROOT/'installer/code'/locale
            engine = (code/'engine.bin').read_bytes()
            icon = (code/'maxpayne.smdh').read_bytes()
            offset, length = struct.unpack_from('<II', engine, 32)
            self.assertEqual(icon[:4], b'SMDH')
            self.assertEqual(engine[offset:offset+length], icon)
            title = icon[520:648].decode('utf-16le').split('\0')[0]
            description = icon[648:904].decode('utf-16le').split('\0')[0]
            self.assertEqual(title, 'MaxPayn3DS ' + locale.upper())
            self.assertIn(' ' + version + ' ', description)
            self.assertIn(('BUILD ' + version + ' ').encode(), engine)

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

    def test_auto_image_selection(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            image = folder/'Max Payne (USA).XISO'
            image.touch()
            (folder/'._Max Payne (USA).XISO').touch()
            self.assertEqual(source_image(folder), image)
            (folder/'another.iso').touch()
            with self.assertRaises(ValueError):
                source_image(folder)
            named = folder/'max_payne.mdf'
            named.touch()
            self.assertEqual(source_image(folder), named)

    def test_xiso_partition_offsets(self):
        from extract_xiso import MAGIC, SECTOR, extract
        with TemporaryDirectory() as scratch:
            root = Path(scratch)
            image = root/'Game.xiso'
            for base in (0, 0x2080000, 0xFD90000, 0x600000):
                with image.open('wb') as stream:
                    stream.seek(base + 32 * SECTOR)
                    stream.write(MAGIC + struct.pack('<II', 33, SECTOR))
                    stream.seek(base + 33 * SECTOR - len(MAGIC))
                    stream.write(MAGIC)
                    stream.write(struct.pack('<HHIIBB', 0, 0, 34, 4, 0, 11) + b'default.xbe')
                    stream.seek(base + 34 * SECTOR)
                    stream.write(b'XBEH')
                dest = root/str(base)
                extract(image, dest)
                self.assertEqual((dest/'default.xbe').read_bytes(), b'XBEH')
            image.write_bytes(bytes(33 * SECTOR) + MAGIC + bytes(3 * SECTOR))
            with self.assertRaisesRegex(ValueError, 'XDVDFS'):
                extract(image, root/'invalid')

    def test_unknown_executables_fail_closed(self):
        from xbox_disc import identify
        image = bytearray(4096)
        image[:4] = b'XBEH'
        struct.pack_into('<II', image, 0x104, 0x10000, 2048)
        struct.pack_into('<III', image, 0x118, 0x10200, 1, 0x10300)
        struct.pack_into('<5I', image, 0x300, 4, 0x11000, 2048, 2048, 2048)
        for data in (b'', image, image[:100]):
            with self.assertRaisesRegex(ValueError, 'SHA-256'):
                identify(data)
        struct.pack_into('<I', image, 0x208, 0x54540003)
        with self.assertRaisesRegex(ValueError, 'No verified animation layout'):
            identify(image)
        struct.pack_into('<I', image, 0x30c, 4096)
        with self.assertRaisesRegex(ValueError, 'Invalid XBE section'):
            identify(image)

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
