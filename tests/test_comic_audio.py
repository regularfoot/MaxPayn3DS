"""Exercise both narration destinations with synthetic disc tables and sample data."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'scripts'))
import comic_audio


PAGES = br'''
// [ignored] { [Geometry] ExportData = "bad.kf2"; }
[Bridge] {
    [geometry] ExportData = "chapter\BridgeCine.kf2";
    [OnInitMessage] String = "this->A_PlaySound( STORY, LineA );";
    [OnExitMessage] String = "this->A_PlaySound(story, empty);";
}
[Bridge_ok] { [geometry] ExportData = "chapter\Bridge.kf2";
              [oninitmessage] String = "this->a_playsound(story,lineA);"; }
[Title] { [geometry] ExportData = "chapter\Title.kf2";
          [oninitmessage] String = "this->a_playsound(story,empty);"; }
'''
STORY = br'''
[Empty] { [Properties] [Default] { [Sound] Filename = placeholder.wav; } }
[LineA] { [Properties] [Default] { [Sound] Filename = "Story\Previous\Take.WAV"; } }
'''


class ComicAudio(unittest.TestCase):
    def setUp(self):
        scratch = TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.pages = self.root/'pages'
        self.pages.mkdir()
        for name in ('bridge', 'bridgecine', 'title', 'black'):
            (self.pages/(name+'.565')).touch()
        self.tables = {'graphicnovelpages.txt': PAGES, 'story.txt': STORY}
        native = SimpleNamespace(member=lambda archive, path: self.tables[Path(path).name])
        modules = patch.dict(sys.modules, pack_native=native)
        modules.start()
        self.addCleanup(modules.stop)

    def disc(self, name, data):
        folder = self.root/name
        folder.mkdir(parents=True)
        (folder/'x_data.ras').touch()
        story = folder/'data/database/sounds/story'
        (story/'previous').mkdir(parents=True)
        (story/'previous/Take.wav').write_bytes(data)
        (story/'bridge.wav').write_bytes(b'wrong file')
        return folder

    def test_both_languages_follow_script_and_clear_stale_silent_page(self):
        def convert(command, check):
            self.assertTrue(check)
            Path(command[-1]).write_bytes(Path(command[command.index('-i')+1]).read_bytes())

        self.disc('pal/english', b'RU')
        self.disc('ntsc', b'EN')
        alternate = self.root/'voice/en/pages'
        alternate.mkdir(parents=True)
        with patch.object(comic_audio.subprocess, 'run', side_effect=convert) as ffmpeg:
            for disc, target in [('pal', self.pages), ('ntsc', alternate)]:
                (target/'title.pcm').write_bytes(b'stale')
                (target/'bridge.pcm').write_bytes(b'old take')
                count = comic_audio.pack(self.root/disc, self.pages, None if disc == 'pal' else alternate)
                self.assertEqual(count, 2)
                self.assertFalse((target/'title.pcm').exists())
            self.assertEqual(ffmpeg.call_count, 2)
        for stem in ('bridge', 'bridgecine'):
            self.assertEqual((self.pages/(stem+'.pcm')).read_bytes(), b'RU')
            self.assertEqual((alternate/(stem+'.pcm')).read_bytes(), b'EN')

    def test_invalid_conversion_preserves_previous_recording(self):
        disc = self.disc('ntsc', b'EN')
        previous = self.pages/'bridgecine.pcm'
        previous.write_bytes(b'previous')
        with patch.object(comic_audio.subprocess, 'run',
                          side_effect=lambda command, check: Path(command[-1]).write_bytes(b'')):
            with self.assertRaisesRegex(ValueError, 'Invalid converted narration'):
                comic_audio.pack(disc, self.pages)
        self.assertEqual(previous.read_bytes(), b'previous')
        self.assertFalse(previous.with_suffix('.partial').exists())

    def test_missing_wave_or_unknown_sound_is_an_error(self):
        disc = self.disc('ntsc', b'EN')
        (disc/'data/database/sounds/story/previous/Take.wav').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing graphic novel recordings'):
            comic_audio.sources(disc, self.pages)
        self.tables['story.txt'] = STORY.replace(b'[LineA]', b'[Other]')
        with self.assertRaisesRegex(ValueError, 'Unknown graphic novel sound'):
            comic_audio.sources(disc, self.pages)

    def test_incomplete_page_table_and_invalid_pcm_are_rejected(self):
        disc = self.disc('ntsc', b'EN')
        mapping = comic_audio.sources(disc, self.pages)
        (self.pages/'extra.565').touch()
        with self.assertRaisesRegex(ValueError, 'images and script disagree'):
            comic_audio.sources(disc, self.pages)
        for stem in ('bridge', 'bridgecine'):
            (self.pages/(stem+'.pcm')).write_bytes(b'ok')
        (self.pages/'title.pcm').write_bytes(b'old')
        with self.assertRaisesRegex(ValueError, 'silent page'):
            comic_audio.verify(mapping, self.pages)
        (self.pages/'title.pcm').unlink()
        (self.pages/'bridge.pcm').write_bytes(b'x')
        with self.assertRaisesRegex(ValueError, 'invalid graphic novel narration'):
            comic_audio.verify(mapping, self.pages)


if __name__ == '__main__':
    unittest.main()
