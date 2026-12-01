"""Build the existing self-contained 3DSX without requiring a console SDK."""
import os
from pathlib import Path, PurePosixPath
import struct

NONE = 0xffffffff


def align(n, step=4):
    return (n + step - 1) // step * step


def name_hash(parent, name, buckets):
    result = parent ^ 123456789
    raw = name.encode('utf-16-le')
    for unit, in struct.iter_unpack('<H', raw):
        result = (((result >> 5) | (result << 27)) ^ unit) & NONE
    return result % buckets


def _name(path):
    p = PurePosixPath(path)
    if not path or p.is_absolute() or any(x in ('', '.', '..') for x in path.split('/')) or '\\' in path or ':' in path or '\0' in path:
        raise ValueError('Unsafe data path: ' + path)
    return p


def write_romfs(out, files):
    """Stream a mapping of relative names to local files into an open file."""
    start = out.tell()
    paths = sorted((_name(name), Path(src)) for name, src in files.items())
    directories = {PurePosixPath('.')}
    for path, _ in paths:
        directories.update(path.parents)
    dirs = sorted(directories, key=lambda x: (len(x.parts), str(x)))
    dir_offsets, file_offsets, at = {}, {}, 0
    for path in dirs:
        dir_offsets[path] = at
        at += 24 + align(len(('' if path == PurePosixPath('.') else path.name).encode('utf-16-le')))
    dir_size, at = at, 0
    for path, _ in paths:
        file_offsets[path] = at
        at += 32 + align(len(path.name.encode('utf-16-le')))
    file_size = at
    # Any nonzero bucket count is supported by libctru. Odd counts keep the
    # metadata small without coupling the converter to 3dsxtool's heuristics.
    dh = [NONE] * max(3, len(dirs) | 1)
    fh = [NONE] * max(3, len(paths) | 1)
    dtable, ftable = bytearray(dir_size), bytearray(file_size)
    child_dirs = {p: [] for p in dirs}
    child_files = {p: [] for p in dirs}
    for p in dirs[1:]: child_dirs[p.parent].append(p)
    for p, _ in paths: child_files[p.parent].append(p)
    for p in dirs:
        name = '' if p == PurePosixPath('.') else p.name
        parent = 0 if not name else dir_offsets[p.parent]
        peers = child_dirs[p.parent] if name else [p]
        i = peers.index(p)
        sibling = dir_offsets[peers[i+1]] if i+1 < len(peers) else NONE
        children, leaves = child_dirs[p], child_files[p]
        bucket = name_hash(parent, name, len(dh)); next_hash = dh[bucket]; dh[bucket] = dir_offsets[p]
        raw = name.encode('utf-16-le')
        entry = struct.pack('<6I', parent, sibling, dir_offsets[children[0]] if children else NONE,
                            file_offsets[leaves[0]] if leaves else NONE, next_hash, len(raw)) + raw
        dtable[dir_offsets[p]:dir_offsets[p]+len(entry)] = entry
    payload_at, data_offsets = 0, {}
    for p, source in paths:
        parent = dir_offsets[p.parent]; peers = child_files[p.parent]; i = peers.index(p)
        sibling = file_offsets[peers[i+1]] if i+1 < len(peers) else NONE
        bucket = name_hash(parent, p.name, len(fh)); next_hash = fh[bucket]; fh[bucket] = file_offsets[p]
        raw = p.name.encode('utf-16-le'); size = source.stat().st_size
        payload_at = align(payload_at, 16); data_offsets[p] = payload_at
        entry = struct.pack('<IIQQII', parent, sibling, payload_at, size, next_hash, len(raw)) + raw
        ftable[file_offsets[p]:file_offsets[p]+len(entry)] = entry
        payload_at += size
    dh_off = 40; dt_off = dh_off + 4*len(dh); fh_off = dt_off + len(dtable)
    ft_off = fh_off + 4*len(fh); blob = align(ft_off + len(ftable), 16)
    if blob + payload_at > NONE - 4096:
        raise ValueError('Game data exceeds the FAT32 file size limit')
    out.write(struct.pack('<10I', 40, dh_off, 4*len(dh), dt_off, len(dtable),
                          fh_off, 4*len(fh), ft_off, len(ftable), blob))
    out.write(struct.pack('<%dI' % len(dh), *dh)); out.write(dtable)
    out.write(struct.pack('<%dI' % len(fh), *fh)); out.write(ftable)
    for path, source in paths:
        target = start + blob + data_offsets[path]
        out.write(bytes(target-out.tell()))
        expected = source.stat().st_size; copied = 0
        with source.open('rb') as f:
            while chunk := f.read(4 << 20):
                out.write(chunk); copied += len(chunk)
        if copied != expected: raise ValueError('Input changed during packaging: ' + str(source))



def pack_3dsx(files, target, engine):
    prefix=bytearray(Path(engine).read_bytes())
    if len(prefix)<44 or prefix[:4]!=b'3DSX' or struct.unpack_from('<H',prefix,4)[0]<44:
        raise ValueError('Invalid builder code file')
    if struct.unpack_from('<I',prefix,40)[0]:
        raise ValueError('Builder code must not contain embedded game data')
    offset=align(len(prefix),16);prefix.extend(bytes(offset-len(prefix)))
    struct.pack_into('<I',prefix,40,offset)
    target=Path(target);target.parent.mkdir(parents=True,exist_ok=True)
    temp=target.with_suffix(target.suffix+'.partial')
    try:
        with temp.open('wb') as out:
            out.write(prefix);write_romfs(out,files)
            if out.tell()>NONE:raise ValueError('The complete 3DSX exceeds the FAT32 file size limit')
            out.flush();os.fsync(out.fileno())
        # Read every packed resource through the existing independent reader.
        from campaign_romfs import Rom
        with temp.open('rb') as src:
            rom=Rom(src)
            if set(rom.index)!=set(files):raise ValueError('Packaged file list differs')
            for name,path in files.items():
                pos,size=rom.index[name];src.seek(pos)
                with Path(path).open('rb') as original:
                    if size!=Path(path).stat().st_size:raise ValueError('Packed size mismatch: '+name)
                    while chunk:=original.read(1<<20):
                        if src.read(len(chunk))!=chunk:raise ValueError('Packed data mismatch: '+name)
        temp.replace(target)
    finally:temp.unlink(missing_ok=True)
