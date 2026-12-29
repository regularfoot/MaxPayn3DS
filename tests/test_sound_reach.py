"""Hear the prologue's distant voices using a locally prepared campaign."""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from world_host.build import build


def verify(assets):
    with TemporaryDirectory() as tmp:
        subprocess.run([build(Path(tmp), 'native_sound_reach.c')], cwd=assets.resolve(), check=True, timeout=60)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    verify(parser.parse_args().assets)
