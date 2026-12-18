"""Build a native logic test with the real map loader and no GPU."""
import os
from pathlib import Path
import subprocess
import sys


def build(folder, source):
    host = Path(__file__).resolve().parent
    native = host.parents[1] / 'source/native'
    runner = folder / Path(source).stem
    cc = os.environ.get('CC', 'cc')
    flags = ['-std=c11', '-O2', '-ffunction-sections', '-fdata-sections', '-fshort-enums']
    includes = ['-I'+str(host), '-I'+str(native)]
    world, support = folder / 'world.o', folder / 'support.o'
    subprocess.run([cc, *flags, *includes, '-c', host/'world.c', '-o', world], check=True)
    subprocess.run([cc, *flags, *includes, '-D__3DS__', '-c', host/'support.c', '-o', support], check=True)
    link = '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections'
    modules = ('director', 'campaign_nav', 'campaign_bounds', 'pose_bank', 'camera_path',
               'save', 'scene', 'touch', 'portal')
    subprocess.run([cc, *flags, '-I'+str(native), host.parent/source, world, support,
                    *(native/(n+'.c') for n in modules), link, '-lm', '-o', runner], check=True)
    return runner
