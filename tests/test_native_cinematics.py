"""Check every authored DO endpoint and level opening with the native director.

Requires assets built from the user's own disc. --chains additionally audits
individual cinematic starts; WAITING means a scene needs prior gameplay setup
or native physics verification. NO_PACKED_CALLER additionally means that no
packed message could send the forced event. Neither counts as a passing scene.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


def verify(assets, jobs=4, chains=False, report=None):
    project = Path(__file__).resolve().parents[1]
    native = project / 'source/native'
    assets = assets.resolve()
    stages = sorted(p.stem for p in assets.glob('*.evt'))
    if len(stages) != 69:
        raise ValueError('Expected all 69 built campaign maps')
    pages = Path(os.environ.get('MP_PAGES', assets/'pages'))
    cues = dict(re.findall(r'\{"(\w+)",(\d+)\}', (native/'comic_cues.h').read_text()))
    if set(cues) != {p.stem.removesuffix('cine') for p in pages.glob('*cine.565')}:
        raise ValueError('Pages that lead into a cutscene do not match comic_cues.h')
    for name, ms in cues.items():
        spoken = (pages/f'{name}.pcm').stat().st_size/2/22050*1000
        if int(ms) > spoken or not (pages/f'{name}cine.pan').exists():
            raise ValueError(f'Bad cutscene page {name}')
    rows = []
    with TemporaryDirectory() as scratch:
        probe = Path(scratch) / 'cinematics'
        modules = ('campaign_nav', 'campaign_bounds', 'pose_bank', 'camera_path', 'save', 'presentation')
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O2', '-Wall', '-Wextra',
                        '-I' + str(native), project / 'tests/native_cinematic_probe.c',
                        *(native / (name + '.c') for name in modules), '-lm', '-o', probe], check=True)

        def run(case):
            stage, mode = case
            result = subprocess.run([probe, assets, stage, '--' + mode], capture_output=True,
                                    text=True, timeout=180)
            if result.returncode:
                raise RuntimeError(f'{stage} {mode}: {result.stderr or result.stdout}')
            return {'stage': stage, 'mode': mode, 'stdout': result.stdout, 'stderr': result.stderr}

        modes = ('cast', 'endpoints', 'boot') + (('chains',) if chains else ())
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            rows = list(pool.map(run, ((stage, mode) for stage in stages for mode in modes)))
    records = [line.split('\t') for row in rows for line in row['stdout'].splitlines()]
    endpoints = sum(int(row[2]) for row in records if row[0] == 'ENDPOINTS')
    cast_cues = sum(int(row[2]) for row in records if row[0] == 'CAST_CAMERAS')
    camera_cues = sum(int(row[3]) for row in records if row[0] == 'CAST_CAMERAS')
    markers = [int(row[2]) for row in records if row[0] == 'NPC_MARKERS']
    boots = Counter(row[2] for row in records if row[0] == 'BOOT')
    status = Counter(row[5] for row in records if row[0] == 'CHAIN')
    # A nested start may rely on an earlier trigger. Only report it as seen
    # if its exact event ran during a completed opening on that same map.
    completed = {r[1] for r in records if r[0] == 'BOOT' and r[2] == 'COMPLETE'}
    covered = {tuple(r[1:5]) for r in records if r[0] == 'COVERED' and r[1] in completed}
    during_opening = [r[1:5] for r in records if r[0] == 'CHAIN' and r[5] == 'WAITING'
                      and tuple(r[1:5]) in covered]
    summary = {'maps': len(stages), 'endpoint_cases': endpoints, 'cast_cues': cast_cues,
               'camera_cues': camera_cues, 'npc_order_markers': sum(markers), 'openings': dict(boots),
               'cinematic_starts': dict(status), 'waiting_seen_in_openings': during_opening, 'records': rows}
    if report:
        report.parent.mkdir(parents=True, exist_ok=True)
        report.write_text(json.dumps(summary, indent=2) + '\n')
    print(f'{endpoints} forward/reverse endpoint cases, including pause/resume, passed on {len(stages)} maps')
    print(f'{cast_cues} authored cast commands and {camera_cues} camera bindings checked')
    print(f'{sum(markers)} NPC order markers on {sum(n > 0 for n in markers)} maps preserved for the entering actor')
    print('Level openings:', dict(boots))
    if chains:
        print('Individual cinematic starts:', dict(status))
        print('Waiting starts reached during completed map openings:', len(during_opening))
        for row in records:
            if row[0] == 'CHAIN' and row[5] == 'NO_PACKED_CALLER':
                print('No caller in packed level, check against the disc:', '\t'.join(row[1:]))
            elif row[0] == 'CHAIN' and row[5] == 'WAITING' and row[1:5] in during_opening:
                continue
            elif row[0] == 'CHAIN' and row[5] != 'COMPLETE':
                print('Needs scene context/native verification:', '\t'.join(row[1:]))
    if boots['GAMEPLAY'] + boots['COMPLETE'] != len(stages) or any(boots[k] for k in ('FAILED', 'WAITING')):
        raise RuntimeError('An opening did not complete')
    return 2 if any(count for state, count in status.items() if state != 'COMPLETE') else 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--chains', action='store_true')
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    raise SystemExit(verify(args.assets, args.jobs, args.chains, args.report))
