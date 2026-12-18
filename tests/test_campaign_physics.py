"""Exercise physical contacts and moving supports using locally prepared levels."""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from world_host.build import build


def verify(assets):
    with TemporaryDirectory() as tmp:
        runner = build(Path(tmp), 'native_campaign_physics.c')
        subprocess.run([runner], cwd=assets.resolve(), check=True, timeout=90)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    verify(parser.parse_args().assets)
