"""Bundle audited precompiled code inputs for the no-SDK installer."""
import hashlib
import json
from pathlib import Path
import shutil
import struct


def source_hash(root):
    digest=hashlib.sha256()
    for path in sorted((root/'source/native').iterdir()):
        if path.suffix in ('.c','.h','.pica'):
            digest.update(path.name.encode()); digest.update(path.read_bytes().replace(b'\r\n', b'\n'))
    return digest.hexdigest()


def bundle(root):
    from build_cia import build_mini
    manifest={'builder_format':1,'version':(root/'VERSION').read_text().strip(),
              'source_sha256':source_hash(root),'languages':{}}
    for locale in ('en','ru'):
        folder=root/'installer/code'/locale;folder.mkdir(parents=True,exist_ok=True)
        files={}
        for src,name in [('maxpayne-native.3dsx','engine.bin'),('native.smdh','maxpayne.smdh')]:
            source=root/('build/installer-'+locale)/src
            data=source.read_bytes()
            if name=='engine.bin':
                if data[:4]!=b'3DSX' or struct.unpack_from('<I',data,40)[0]!=0:
                    raise ValueError('Refusing to distribute a binary containing RomFS/game data')
            target=folder/name;shutil.copyfile(source,target);files[name]=hashlib.sha256(data).hexdigest()
        mini = build_mini(root, locale)
        files[mini.name] = hashlib.sha256(mini.read_bytes()).hexdigest()
        manifest['languages'][locale]={'files':files}
    (root/'installer/code.json').write_text(json.dumps(manifest,indent=2)+'\n')


if __name__=='__main__':bundle(Path(__file__).resolve().parents[1])
