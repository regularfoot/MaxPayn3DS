"""Locate the game archives and identify supported Xbox revisions and Windows copies."""

from hashlib import file_digest, sha256
import os
import re

from xbe_layout import compatible_code

PAL_XBE = '212c47d25f96b68996d085abf93cb43464b8cf34f156081b4919866a2be74102'
NTSC_XBE = '3e95f75a29bfd37b2d17d2ee8490fa2c4c516faf8b37a6b7ef5860fa83375b90'
REVISIONS = {PAL_XBE: 'PAL', NTSC_XBE: 'NTSC'}


def is_pc(disc):
    return (disc / 'maxpayne.exe').is_file() and not (disc / 'default.xbe').is_file()


def archive_root(disc):
    for folder in (disc / 'english', disc):
        if (folder / 'x_data.ras').is_file():
            return folder
    raise FileNotFoundError(f'Cannot find x_data.ras in {disc} or {disc / "english"}')


def identify(image):
    digest = sha256(image).hexdigest()
    if digest in REVISIONS:
        return REVISIONS[digest], None
    try:
        return 'compatible', compatible_code(image)
    except ValueError as exc:
        raise ValueError(f'Unsupported default.xbe revision: {exc}. SHA-256 {digest}') from None


def revision(disc):
    if is_pc(disc):
        from pc_executable import constructor
        constructor((disc / 'maxpayne.exe').read_bytes())
        return 'PC'
    executable = disc / 'default.xbe'
    if not executable.is_file():
        raise ValueError('Missing default.xbe at the root of the Xbox game partition')
    if executable.stat().st_size > 32 << 20:
        raise ValueError('Unexpected default.xbe size')
    return identify(executable.read_bytes())[0]


def pc_language(disc):
    # Translations share file names. Only Russian text is mostly high bytes.
    from pack_native import member
    text = member(archive_root(disc) / 'x_english.ras', 'data/database/stringtable.txt')
    strings = b''.join(re.findall(rb'"([^"]*)"', text))
    return 'ru' if sum(c >= 0xc0 for c in strings) * 2 > len(strings) else 'en'


def language(disc):
    selected = os.getenv('MP_LANG', 'auto')
    if selected == 'auto':
        if is_pc(disc):
            return pc_language(disc)
        executable = disc / 'default.xbe'
        if not executable.is_file():
            return 'ru'
        name = revision(disc)
        if name != 'compatible':
            return 'en' if name == 'NTSC' else 'ru'
        # Region alone cannot distinguish a localized PAL disc from English.
        archive = archive_root(disc) / 'x_english.ras'
        with archive.open('rb') as stream:
            digest = file_digest(stream, 'sha256').hexdigest()
        return 'ru' if digest == 'e9294ede85f48d17a4ed67926a70c78cbd74a3a19bed2b0f1ddc30a166ce46da' else 'en'
    if selected in ('ru', 'en'):
        return selected
    raise ValueError('MP_LANG must be auto, ru or en')


def movie_source(disc, name):
    archives = archive_root(disc)
    return next((p for folder in (archives / '60', archives / '50', archives)
                 if (p := folder / (name + '.bik')).is_file()),
                next((p for p in (disc / 'movies').glob(name + '.*')), None))
