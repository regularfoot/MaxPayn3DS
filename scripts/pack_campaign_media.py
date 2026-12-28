"""Convert graphic-novel pages and scripted sounds referenced by local campaign data."""
import argparse
import json
import mmap
import os
from pathlib import Path
import re
import struct

from dade.maxpayne import ras
import comic_audio
import comic_panels
from pack_native import write_screen
from xbox_disc import archive_root, is_pc, language


CONTROL_LABELS = {
    'BULLETTIME': 'the Bullet Time meter',
    'CROUCH': '(tap Crouch)',
    'JUMP': 'B',
    'NEXTWEAPONCATEGORY': 'Y',
    'NEXTWEAPONTYPE': 'Y',
    'PAINKILLER': 'SELECT',
    'PAUSE': 'START',
    'RELOAD': 'X',
    'SHOOT': 'R',
    'USE': 'A',
}
SHOOT_DODGE_HINTS = {'tip_15', 'tip_shootdodge', 'string_subway_tip_shootdodge'}


# Keyboard and mouse names written out in the hints of the Windows version.
KEYBOARD = (
    (r'\bmousewheel or by pressing \d(?:-\d)?(?:\.\.\.)?', 'Y'),
    (r'\bF9 again to Quickload\b', 'A again to load last saved game'),
    (r'\bF(?:1|2|5|9)\b', 'START'),
    (r'\bEsc\b', 'B'),
    (r'\bkey(?= \()', 'button'),
    (r'\bdirection key\b', 'direction'),
)


def replace_keyboard(text):
    for pattern, label in KEYBOARD:
        text = re.sub(pattern, label, text)
    return text


def format_controls(key, text):
    def label(match):
        action = match[1]
        if action == 'BULLETTIME' and key in SHOOT_DODGE_HINTS:
            return 'L'
        return CONTROL_LABELS.get(action, match[0])
    return re.sub(r'#([A-Z_]+)#', label, text)


def stage_info(source,out,english):
    parts=('I','II','III')
    rows=[]
    for level in json.loads((source/'levels.json').read_text()):
        match=re.fullmatch(r'LNID_PART([123])_(PROLOGUE|CHAPTER(\d+))',level['levelname'],re.I)
        if match:
            number=parts[int(match[1])-1]
            if english:
                chapter=f'Chapter {match[3]}' if match[3] else 'Prologue'
                title=f'Part {number} / {chapter}'
            else:
                chapter=f'Глава {match[3]}' if match[3] else 'Пролог'
                title=f'Часть {number}   /   {chapter}'
        elif english:
            title={'startup_level':'Opening','tutorial':'Tutorial','end_combat':'Last Challenge'}[level['id']]
        else:
            title={'startup_level':'Вступление','tutorial':'Обучение','end_combat':'Последняя схватка'}[level['id']]
        color=[int(n) for n in re.findall(r'\d+',level.get('fogcolor','0 0 0'))]
        fog=(color[0]<<16)|(color[1]<<8)|color[2]
        rows.append(struct.pack('<32s64s2I2f',level['id'].encode(),title.encode(),
            level.get('fogging','false').lower()=='true',fog,float(level.get('fogstart',5)),float(level.get('fogend',130))))
    (out/'stages.idx').write_bytes(struct.pack('<4sI',b'MPSI',len(rows))+b''.join(rows))


def loading_screens(disc,source,out):
    dest=out/'loading';dest.mkdir(parents=True,exist_ok=True)
    with (archive_root(disc)/'x_english.ras').open('rb') as file,mmap.mmap(file.fileno(),0,access=mmap.ACCESS_READ) as data:
        entries={e.path.lower():e for e in ras.read_directory(data).entries}
        for level in json.loads((source/'levels.json').read_text()):
            name=Path(level['loadingscreen'].replace(chr(92),'/')).name.lower()
            name=Path(name).stem
            key='data/database/levels/autosave/'+name+'.dds'
            write_screen(ras.member_bytes(data,entries[key]),dest/(level['id']+'.565'),comic=True,preserve_aspect=name=='p0l0')


def apply_objective_translation(table, path):
    """Optional user-supplied UTF-8 key/TAB/text overlay; no game text is bundled."""
    for number, line in enumerate(Path(path).read_text(encoding='utf-8').splitlines(), 1):
        if not line or line.startswith('#'):
            continue
        if '\t' not in line:
            raise ValueError(f'Expected a tab on translation line {number}')
        key, text = line.split('\t', 1)
        if not re.fullmatch(r'[a-z0-9_-]{1,100}', key) or '\0' in text:
            raise ValueError(f'Invalid translation line {number}')
        target = table/(key+'.txt')
        if not target.is_file():
            raise ValueError(f'Translation key is absent from the supplied game files: {key}')
        target.write_text(text+'\n', encoding='utf-8', newline='\n')


def pack(disc,source,out):
    locale=language(disc)
    english=locale=='en'
    stage_info(source,out,english)
    loading_screens(disc,source,out)
    archives=archive_root(disc)
    pages=out/'pages'
    pages.mkdir(parents=True,exist_ok=True)
    zoom=out/'pages-zoom'
    zoom.mkdir(exist_ok=True)
    with (archives/'x_english.ras').open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as data:
        entries=list(ras.read_directory(data).entries)
        geometry={Path(e.path.lower()).stem:e for e in entries
                  if 'graphicnovelpages' in Path(e.path.lower()).parts and e.path.lower().endswith('.kf2')}
        for entry in entries:
            path=Path(entry.path.lower())
            if 'graphicnovelpages' not in path.parts or path.suffix!='.dds':continue
            dest=pages/(path.stem+'.565')
            image=ras.member_bytes(data,entry)
            tmp=dest.with_suffix('.partial');write_screen(image,tmp,comic=True);tmp.replace(dest)
            if path.stem!='black':
                comic_panels.pack(ras.member_bytes(data,geometry[path.stem]),image,dest.with_suffix('.pan'))
                large=zoom/dest.name
                tmp=large.with_suffix('.partial');write_screen(image,tmp,comic=True,size=(800,480));tmp.replace(large)
    comic_audio.pack(disc,pages)
    table=(out/'objectives')
    table.mkdir(exist_ok=True)
    with (archives/'x_english.ras').open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as data:
        entry=next(e for e in ras.read_directory(data).entries if e.path.lower()=='data/database/stringtable.txt')
        strings=ras.member_bytes(data,entry).decode('cp1251')
    for key,body in re.findall(r'^\[(\w+)\]\s*String\s*=\s*"([^"]*)"',strings,re.M|re.I):
        key = key.lower()
        text = format_controls(key, body)
        if is_pc(disc):
            text = replace_keyboard(text)
        (table / (key + '.txt')).write_text(text + '\n', encoding='utf-8', newline='\n')
    if path := os.getenv('MP_OBJECTIVE_TRANSLATION'):
        apply_objective_translation(table, path)
    from pack_campaign_text import pack as pack_text
    pack_text(out)
    print(f'{len(list(pages.glob("*.565")))} pages, {len(list(pages.glob("*.pcm")))} narrations')
    (out/'language.txt').write_text(locale+'\n')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for a in ('disc','source','output'):p.add_argument(a,type=Path)
    args=p.parse_args()
    pack(args.disc,args.source,args.output)
