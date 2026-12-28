"""Lay out an installed Windows copy of Max Payne the way the converters read a disc.

Nothing is written to the game folder. Pictures get the combined colour and mask that
the console release stores in one file, and sounds become loose files.
"""
import argparse
import mmap
import re
import shutil
import struct
from collections import namedtuple
from io import BytesIO
from pathlib import Path

from dade.maxpayne import ras
from dade.maxpayne.crypto import next_seed
from PIL import Image

ARCHIVES = ('x_data', 'x_english', 'x_music', 'x_level1', 'x_level2', 'x_level3')
PICTURES = ('.jpg', '.tga', '.pcx')
SEED = 1
Stored = namedtuple('Stored', 'path size data')


def encrypt(data):
    # Inverse of dade.maxpayne.crypto.decrypt.
    seed, out = SEED, bytearray(len(data))
    for index, byte in enumerate(data):
        seed = next_seed(seed)
        value = (byte - seed & 255) ^ ((index & 255) + 3) * 6 & 255
        turn = index % 5
        out[index] = (value >> turn | value << 8 - turn) & 255
    return bytes(out)


def write_archive(path, files):
    folders, table = {}, bytearray()
    for file in files:
        folder, _, name = file.path.replace('/', '\\').rpartition('\\')
        number = folders.setdefault(folder+'\\', len(folders))
        table += name.encode('latin-1')+b'\0'+struct.pack('<6I16x', file.size, len(file.data), 0, number, 0, 0)
    names = b''.join(folder.encode('latin-1')+bytes(17) for folder in folders)
    header = struct.pack('<4If4I', len(files), len(folders), len(table), len(names), 1.2, 0, 0, 0, 0)
    temporary = path.with_suffix('.partial')
    with temporary.open('wb') as out:
        out.write(b'RAS\0'+struct.pack('<i', SEED)+encrypt(header)+encrypt(table)+encrypt(names))
        for file in files:
            out.write(file.data)
    temporary.replace(path)


def combine(colour, mask):
    image = Image.open(BytesIO(colour)).convert('RGB')
    image.putalpha(Image.open(BytesIO(mask)).convert('L').resize(image.size))
    out = BytesIO()
    image.save(out, 'PNG', compress_level=1)
    return out.getvalue()


def mask_names(stem):
    folder, _, name = stem.rpartition('/')
    yield from (stem+'_alpha', stem+'alpha', stem+'_mask', stem+'_a', f'{folder}/a_{name}')
    if '/worldspheres/' in stem and name.endswith('_c'):
        yield stem[:-1]+'a'


def pictures(archive, entries):
    """Yield the console name and combined data of every picture that has one."""
    stems = {}
    for path in entries:
        stem, dot, kind = path.rpartition('.')
        if dot+kind in PICTURES and '/decals/' not in path:
            current = stems.get(stem)
            if current is None or PICTURES.index(dot+kind) < PICTURES.index('.'+current.rpartition('.')[2]):
                stems[stem] = path
    for stem, path in stems.items():
        data = ras.member_bytes(archive, entries[path])
        mask = next((stems[name] for name in mask_names(stem) if name in stems), None)
        if mask:
            data = combine(data, ras.member_bytes(archive, entries[mask]))
        # The console release keeps loading pictures in their own folder.
        name = re.sub(r'(/levels)/(?:.*/)?autosave/', r'\1/autosave/', stem)
        yield path, name+'.dds', data, bool(mask)


def prepare(folder, output):
    for name in ARCHIVES:
        if not (folder/(name+'.ras')).is_file():
            raise ValueError(f'Missing {name}.ras in the Max Payne folder')
    output.mkdir(parents=True, exist_ok=True)
    headers = []
    for name in ARCHIVES:
        with (folder/(name+'.ras')).open('rb') as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as archive:
            entries = {e.path.lower(): e for e in ras.read_directory(archive).entries}
            changed, added = {}, []
            for path, console, data, masked in pictures(archive, entries):
                added.append(Stored(console, len(data), data))
                if masked:
                    changed[path] = data
            files = []
            for path, entry in entries.items():
                if path.endswith('.wav'):
                    target = output/path
                    if '..' in Path(path).parts or Path(path).is_absolute():
                        raise ValueError(f'Unexpected name in {name}.ras: {path}')
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes(ras.member_bytes(archive, entry))
                    continue
                if path.endswith('.h'):
                    data = ras.member_bytes(archive, entry)
                    headers.append(Stored(path, len(data), data))
                data = changed.get(path)
                if data is None:
                    files.append(Stored(path, entry.size, archive[entry.offset:entry.offset+entry.stored_size]))
                else:
                    files.append(Stored(path, len(data), data))
            write_archive(output/(name+'.ras'), files+added)
            print(f'{name}: {len(files)} files, {len(added)} pictures', flush=True)
    write_archive(output/'x_headers.ras', headers)
    if (folder/'movies').is_dir():
        (output/'movies').mkdir(exist_ok=True)
        for movie in (folder/'movies').iterdir():
            if movie.suffix.lower() in ('.mpg', '.bik', '.avi'):
                shutil.copyfile(movie, output/'movies'/movie.name.lower())
    shutil.copyfile(folder/'maxpayne.exe', output/'maxpayne.exe')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    prepare(args.folder, args.output)
