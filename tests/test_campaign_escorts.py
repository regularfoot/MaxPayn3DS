"""Exercise authored escorts against actual map collision, without rendering.

Requires locally converted campaign assets. These tests complement the script
transition sweep: they must wait for the escort, never sweep unrelated triggers.
Combat, poses and native locomotion still require emulator/console checks.
"""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from world_host.build import build


def verify(assets):
    with TemporaryDirectory() as tmp:
        folder = Path(tmp)
        runner = build(folder, 'native_campaign_escort.c')
        cases = [('p1_l1-2', '::r01::helper'), ('p1_l3b-1', '::helper::helper'),
                 ('p3_l3-2', '::b::helper'), ('p3_l3-3', '::storage::scientist')]
        for fps in (20, 30, 60):
            for stage, actor in cases:
                result = subprocess.run([runner, assets.resolve(), stage, actor, str(fps)], cwd=folder,
                                        capture_output=True, text=True, timeout=90)
                if result.returncode:
                    raise RuntimeError(f'{stage} at {fps} Hz failed:\n{result.stdout}\n{result.stderr[-6000:]}')
                print(f'{stage}: {actor}, physical route at {fps} Hz passed', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    verify(parser.parse_args().assets)
