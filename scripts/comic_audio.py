"""Resolve graphic novel narration from the two sound tables on the user's disc."""
from pathlib import Path
import re
import shutil
import subprocess

from xbox_disc import archive_root


def _script(text):
    return re.sub(r'//[^\r\n]*|/\*.*?\*/', '', text, flags=re.S).lower()


def narration_paths(pages_script, story_script):
    """Map image stems to disc-relative sound paths, retaining explicit silence."""
    story = _script(story_script)
    groups = list(re.finditer(r'\[(\w+)\]\s*\{\s*\[properties\]', story))
    sounds = {}
    for index, group in enumerate(groups):
        end = groups[index+1].start() if index+1 < len(groups) else len(story)
        match = re.search(r'\bfilename\s*=\s*([^;]+);', story[group.end():end])
        if match:
            sounds[group[1]] = match[1].strip().strip('"').replace('\\', '/')

    # A note and its cinematic variant can share a recording. Neither the
    # image filename nor the note number reliably identifies that recording.
    paths = {}
    for note, body in re.findall(r'\[(\w+)\]\s*\{([^{}]*)\}', _script(pages_script)):
        geometry = re.search(r'\bexportdata\s*=\s*"([^"]+)"', body)
        sound = re.search(r'\[oninitmessage\]\s*string\s*=\s*"[^"]*?\ba_playsound\s*'
                          r'\(\s*story\s*,\s*(\w+)\s*\)', body)
        if not geometry or not sound:
            raise ValueError(f'Missing graphic novel geometry or narration for {note}')
        stem = Path(geometry[1].replace('\\', '/')).stem
        key = sound[1]
        if key != 'empty' and key not in sounds:
            raise ValueError(f'Unknown graphic novel sound {key} for {note}')
        source = None if key == 'empty' else sounds[key]
        if stem in paths and paths[stem] != source:
            raise ValueError(f'Conflicting narration for {stem}')
        paths[stem] = source
    if not paths:
        raise ValueError('No graphic novel pages found in the game files')
    return paths


def sources(disc, pages):
    from pack_native import member
    root = archive_root(disc)
    paths = narration_paths(
        member(root/'x_english.ras', 'data/database/graphicnovelpages/graphicnovelpages.txt').decode('latin1'),
        member(root/'x_data.ras', 'data/database/sounds/story.txt').decode('latin1'))
    images = {p.stem for p in pages.glob('*.565')} - {'black'}
    if images != paths.keys():
        raise ValueError(f'Graphic novel images and script disagree: {sorted(images ^ paths.keys())}')
    folder = root/'data/database/sounds'
    waves = {p.relative_to(folder).as_posix().casefold(): p for p in (folder/'story').rglob('*')
             if p.suffix.lower() == '.wav'}
    missing = {path for path in paths.values() if path and path not in waves}
    if missing:
        raise ValueError(f'Missing graphic novel recordings in the game files: {sorted(missing)}')
    return {stem: waves[path] if path else None for stem, path in paths.items()}


def verify(mapping, output):
    for stem, source in mapping.items():
        pcm = output/(stem+'.pcm')
        if source is None:
            if pcm.exists():
                raise ValueError(f'Unexpected narration on silent page {stem}')
        elif not pcm.is_file() or not pcm.stat().st_size or pcm.stat().st_size % 2:
            raise ValueError(f'Missing or invalid graphic novel narration: {pcm}')


def pack(disc, pages, output=None):
    mapping = sources(disc, pages)
    output = output or pages
    output.mkdir(parents=True, exist_ok=True)
    converted = {}
    for stem, source in mapping.items():
        pcm = output/(stem+'.pcm')
        if source is None:
            pcm.unlink(missing_ok=True)
            continue
        tmp = pcm.with_suffix('.partial')
        try:
            if source in converted:
                shutil.copyfile(converted[source], tmp)
            else:
                subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-i', source,
                                '-ac', '1', '-ar', '22050', '-f', 's16le', tmp], check=True)
            if not tmp.stat().st_size or tmp.stat().st_size % 2:
                raise ValueError(f'Invalid converted narration for {stem}')
            tmp.replace(pcm)
        finally:
            tmp.unlink(missing_ok=True)
        converted[source] = pcm
    verify(mapping, output)
    return sum(source is not None for source in mapping.values())
