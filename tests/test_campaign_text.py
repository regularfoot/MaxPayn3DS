"""Captions must not carry the line ending of the system that converted them."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
from pack_campaign_text import encode


class CampaignTextTest(unittest.TestCase):
    def test_windows_line_endings(self):
        with TemporaryDirectory() as a, TemporaryDirectory() as b:
            for folder,end in ((a,b'\n'),(b,b'\r\n')):
                (Path(folder)/'one.txt').write_bytes(b'Find the exit.'+end+b'not shown'+end)
                (Path(folder)/'two.txt').write_bytes(b'Auto: '+end)
            self.assertEqual(encode(Path(a)),encode(Path(b)))
            self.assertTrue(encode(Path(b)).endswith(b'one\0Find the exit.\0two\0Auto: \0'))
            self.assertNotIn(b'\r',encode(Path(b)))


if __name__=='__main__':unittest.main()
