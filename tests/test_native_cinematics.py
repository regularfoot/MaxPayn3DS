"""Check every authored DO endpoint and level opening with the native director.

Requires assets built from the user's own disc. --chains additionally audits
individual cinematic starts; WAITING means a scene needs prior gameplay setup
or native physics verification, and is never reported as a passing scene.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def verify(assets, jobs=4, chains=False, report=None):
    project = Path(__file__).resolve().parents[1]
    native = project / 'source/native'
    assets = assets.resolve()
    stages = sorted(p.stem for p in assets.glob('*.evt'))
    if len(stages) != 69:
        raise ValueError('Expected all 69 built campaign maps')
    rows = []
    with TemporaryDirectory() as scratch:
        probe = Path(scratch) / 'cinematics'
        modules = ('campaign_nav', 'campaign_bounds', 'pose_bank', 'camera_path', 'save')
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

        modes = ('endpoints', 'boot', 'chains') if chains else ('endpoints', 'boot')
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            rows = list(pool.map(run, ((stage, mode) for stage in stages for mode in modes)))
    records = [line.split('\t') for row in rows for line in row['stdout'].splitlines()]
    endpoints = sum(int(row[2]) for row in records if row[0] == 'ENDPOINTS')
    boots = Counter(row[2] for row in records if row[0] == 'BOOT')
    status = Counter(row[5] for row in records if row[0] == 'CHAIN')
    summary = {'maps': len(stages), 'endpoint_cases': endpoints, 'openings': dict(boots),
               'cinematic_starts': dict(status), 'records': rows}
    if report:
        report.parent.mkdir(parents=True, exist_ok=True)
        report.write_text(json.dumps(summary, indent=2) + '\n')
    print(f'{endpoints} forward/reverse endpoint cases, including pause/resume, passed on {len(stages)} maps')
    print('Level openings:', dict(boots))
    if chains:
        print('Individual cinematic starts:', dict(status))
        for row in records:
            if row[0] == 'CHAIN' and row[5] != 'COMPLETE':
                print('Needs scene context/native verification:', '\t'.join(row[1:]))
    if any(boots[k] for k in ('FAILED', 'WAITING')):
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
