"""Prepare private game data with portable tools; no compiler or 3DS SDK needed."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import ssl
import subprocess
import sys
import urllib.request
import zipfile


def sha256(path):
    with Path(path).open('rb') as f: return hashlib.file_digest(f, 'sha256').hexdigest()


IMAGE_TYPES = ('.iso', '.xiso', '.mdf')


PC_FILES = ('maxpayne.exe', 'x_data.ras', 'x_english.ras', 'x_music.ras',
            'x_level1.ras', 'x_level2.ras', 'x_level3.ras')


def source_folder(root):
    """Find a Windows copy of the game beside the launcher."""
    folders = [p for p in root.iterdir() if p.is_dir() and not p.name.startswith('.')
               and all((p/name).is_file() for name in PC_FILES)]
    if len(folders) > 1:
        raise ValueError('Several Max Payne folders are beside the installer. Keep only one there.')
    return folders[0] if folders else None


def prepare_folder(folder, private):
    """Rearrange a Windows copy for the converters; the game folder is only read."""
    from pc_disc import prepare
    from pc_executable import constructor
    print('Checking the Max Payne folder...', flush=True)
    constructor((folder/'maxpayne.exe').read_bytes())
    digest = hashlib.sha256()
    movies = sorted(p for p in (folder/'movies').iterdir() if p.is_file()) if (folder/'movies').is_dir() else []
    for path in (*(folder/name for name in PC_FILES), *movies, Path(__file__).with_name('pc_disc.py')):
        digest.update(path.name.lower().encode())
        digest.update(bytes.fromhex(sha256(path)))
    source_id = digest.hexdigest()
    disc = private/'discs'/source_id[:16]
    if not (disc/'.extracted').is_file():
        if shutil.disk_usage(private).free < 6 << 30:
            raise ValueError('At least 6 GiB free space is needed for first-time conversion.')
        stage = disc.with_name(disc.name+'.partial')
        if stage.exists(): shutil.rmtree(stage)
        prepare(folder, stage)
        (stage/'.extracted').write_text(source_id+'\n')
        if disc.exists(): shutil.rmtree(disc)
        stage.replace(disc)
    return disc, source_id


def source_image(root):
    candidates = [p for p in root.iterdir() if not p.name.startswith('.')
                  and p.suffix.lower() in IMAGE_TYPES and p.is_file()]
    named = [p for p in candidates if p.stem.lower() == 'max_payne']
    if len(named) == 1:
        return named[0]
    if len(candidates) != 1:
        raise ValueError('Place your Max Payne folder (Windows version) or one original Xbox ISO, XISO or MDF beside the installer. '
                         'If several are present, name just one max_payne.iso, max_payne.xiso or max_payne.mdf.')
    return candidates[0]


def disc_fingerprint(disc):
    digest=hashlib.sha256()
    for path in sorted(p for p in disc.rglob('*') if p.is_file() and p.name != '.extracted'):
        digest.update(path.relative_to(disc).as_posix().encode())
        digest.update(bytes.fromhex(sha256(path)))
    return digest.hexdigest()


def converter_fingerprint(root):
    digest=hashlib.sha256()
    unchanged_assets={'install_game.py','build_cia.py','bundle_builder_code.py','build_image.py','campaign_romfs.py','build_native.py'}
    files=[f for f in (root/'scripts').glob('*.py') if f.name not in unchanged_assets]
    files.extend([root/'installer/requirements.txt',root/'installer/sources.json',
                  root/'scripts/particle_atlas_layout.json'])
    for path in sorted(files):digest.update(path.name.encode());digest.update(path.read_bytes())
    return digest.hexdigest()


def download_source(item, name, private):
    import certifi
    archive = private/'downloads'/(name+'.zip'); archive.parent.mkdir(parents=True, exist_ok=True)
    if not archive.is_file() or sha256(archive) != item['sha256']:
        temp = archive.with_suffix('.partial')
        request = urllib.request.Request(item['url'], headers={'User-Agent':'MaxPayn3DS-installer'})
        with urllib.request.urlopen(request, context=ssl.create_default_context(cafile=certifi.where()), timeout=90) as src, temp.open('wb') as out:
            shutil.copyfileobj(src, out, 1 << 20)
        if sha256(temp) != item['sha256']: raise ValueError('Source download checksum mismatch: '+name)
        temp.replace(archive)
    folder = private/'libraries'/name
    stamp = folder/'.source-sha256'
    if stamp.is_file() and stamp.read_text().strip() == item['sha256']: return folder
    stage = folder.with_name(name+'.partial')
    if stage.exists(): shutil.rmtree(stage)
    stage.mkdir(parents=True)
    with zipfile.ZipFile(archive) as z:
        for entry in z.infolist():
            parts = PurePosixPath(entry.filename).parts
            if len(parts) < 2: continue
            relative = PurePosixPath(*parts[1:])
            if relative.is_absolute() or any(p in ('.','..') or ':' in p or '\\' in p for p in relative.parts):
                raise ValueError('Unsafe source archive path')
            if (entry.external_attr >> 16) & 0o170000 == 0o120000: raise ValueError('Source archive contains a symlink')
            target = stage/relative
            if entry.is_dir(): target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(entry) as src, target.open('wb') as dst: shutil.copyfileobj(src,dst)
    (stage/'.source-sha256').write_text(item['sha256']+'\n')
    if folder.exists(): shutil.rmtree(folder)
    stage.replace(folder)
    return folder


def prepare_tools(root, private):
    sources = json.loads((root/'installer/sources.json').read_text())
    modules = [download_source(item, name, private) for name, item in sources.items()]
    os.environ['PYTHONPATH'] = os.pathsep.join(map(str, modules))
    sys.path[:0] = list(map(str, modules))
    import imageio_ffmpeg
    binary = Path(imageio_ffmpeg.get_ffmpeg_exe())
    tools = private/'bin'; tools.mkdir(exist_ok=True)
    ffmpeg = tools/('ffmpeg.exe' if os.name == 'nt' else 'ffmpeg')
    if not ffmpeg.is_file() or ffmpeg.stat().st_size != binary.stat().st_size:
        shutil.copyfile(binary, ffmpeg); ffmpeg.chmod(0o755)
    os.environ['PATH'] = str(tools)+os.pathsep+os.environ.get('PATH','')
    os.environ['PYTHONUTF8'] = '1'
    os.environ.pop('MP_OBJECTIVE_TRANSLATION', None)


def check_tools():
    import importlib
    import numpy
    from PIL import Image
    from dade.maxpayne import ras, ldb
    from max_payne_sdk.max_ldb import MaxLDBReader
    from max_payne_sdk.max_kf2 import MaxKF2Reader
    from lz4.block import compress, decompress
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_32
    from unicorn.x86_const import UC_X86_REG_EAX
    raw = bytes(range(256))*16
    assert decompress(compress(raw, store_size=False), uncompressed_size=len(raw)) == raw
    cpu = Uc(UC_ARCH_X86, UC_MODE_32); cpu.mem_map(0x1000, 0x1000)
    cpu.mem_write(0x1000, b'\xb8\x2a\0\0\0'); cpu.emu_start(0x1000, 0x1005)
    assert cpu.reg_read(UC_X86_REG_EAX) == 42
    subprocess.run(['ffmpeg','-hide_banner','-version'], stdout=subprocess.DEVNULL, check=True)
    assert Image.new('RGB',(2,2)).size == (2,2) and numpy.eye(2).shape == (2,2)
    for step in conversion_steps(Path('.'),Path('.'),Path('.'),Path('.')):
        importlib.import_module(step[1][:-3])
    print('Portable Python, importers, textures, animation emulator, LZ4 and FFmpeg are ready.', flush=True)


def conversion_steps(disc, source, native, campaign):
    # Same order and converters as the documented source build. No make, C
    # compiler, devkitARM or console SDK is installed on the player's computer.
    return [
        ('Read game files', 'campaign_source.py', disc, source),
        ('Menu and player assets', 'pack_native.py', disc, native),
        ('Campaign maps', 'pack_campaign.py', disc, campaign, '--texture-limit', '512'),
        ('Scripts', 'pack_campaign_events.py', source, campaign, '--disc', disc),
        ('Game rules', 'pack_campaign_rules.py', disc, campaign),
        ('Room bounds', 'pack_campaign_bounds.py', campaign),
        ('Collision surfaces', 'pack_room_surfaces.py', disc, campaign),
        ('Navigation', 'pack_campaign_nav.py', disc, campaign),
        ('Original comics and captions', 'pack_campaign_media.py', disc, source, campaign),
        ('Audio', 'pack_campaign_audio.py', disc, source, campaign/'audio.bank'),
        ('Characters', 'pack_campaign_cast.py', disc, source, campaign),
        ('Faces', 'pack_campaign_faces.py', disc, campaign),
        ('Camera paths', 'pack_campaign_cameras.py', disc, source, campaign/'cameras.pak'),
        ('Animations', 'pack_campaign_poses.py', disc, campaign),
        ('Animation messages', 'pack_campaign_cues.py', disc, campaign),
        ('Weapons and pickups', 'pack_campaign_items.py', disc, source, campaign),
        ('Particles', 'pack_campaign_particles.py', disc, campaign/'particles.pak'),
        ('Projectiles and decals', 'pack_campaign_projectiles.py', disc, campaign/'projectiles.bin'),
        ('Movement', 'pack_campaign_moves.py', disc, campaign/'moves.anim'),
        ('Movies', 'pack_campaign_movies.py', disc, campaign),
    ]


def validate_assets(native, campaign, locale, disc=None):
    from campaign_refs import check_maps, validate
    from check_engine_limits import check as check_engine_limits
    from pack_campaign_text import encode
    if (native/'language.txt').read_text().strip() != locale or (campaign/'language.txt').read_text().strip() != locale:
        raise ValueError('Converted language mismatch')
    maps=check_maps(campaign)
    check_engine_limits(campaign)
    for extension in ('evt','bounds','nav','surf','lights','dlg','blast'):
        if {f.stem for f in campaign.glob('*.'+extension)} != maps: raise ValueError('Incomplete '+extension+' files')
    for pattern, count in [('pages/*.565',211),('cast/*.actor',47),('cases/*.mesh',5),('weapons/*.mesh',13),
                           ('weapons/*.motion',13),('weapons/*.fx',13),('loading/*.565',len(maps))]:
        if len(list(campaign.glob(pattern))) != count: raise ValueError('Incomplete '+pattern)
    required=('transitions.bin','difficulty.bin','combatants.bin','skin_rules.bin','bones.bind','bones.rest',
              'poses.norm','bone_sets.bind','bones.tree','left_grip.bind','cues.bin','torso.bind',
              'faces/max_payne.face','faces/young_max_payne.face','particles.pak','decals.pak','cameras.pak',
              'poses.pak','poses.idx','poses.meta','animations.source.json','stages.idx','audio.bank',
              'projectiles.bin','moves.anim','cast/rat.mesh','cast/rat.anim','items/medipack_small.mesh',
              'items/berettadual.mesh','weapons/m79.mesh','pages/p1l0a_001.565')
    for name in required:
        if not (campaign/name).is_file(): raise ValueError('Missing '+name)
    for name in ('weapons.ui','menu.ui','pause.tex','lower.ui'):
        if not (native/name).is_file(): raise ValueError('Missing '+name)
    from animation_rules import verify_effect_bindings
    verify_effect_bindings(campaign)
    if (campaign/'texts.bin').read_bytes() != encode(campaign/'objectives'): raise ValueError('Caption bank mismatch')
    if disc is not None:
        from verify_retail_animations import verify as verify_animations
        from verify_weapon_effects import verify as verify_effects
        from pack_campaign import verify_lights
        from pack_campaign_movies import MOVIES
        import comic_audio
        from xbox_disc import movie_source
        for name in MOVIES:
            if bool(movie_source(disc,name)) != (campaign/(name+'.mpv')).is_file():
                raise ValueError('Incomplete movies: '+name)
        pages=campaign/'pages'
        if {p.stem for p in pages.glob('*.pan')} != {p.stem for p in pages.glob('*.565')} - {'black'}:
            raise ValueError('Incomplete graphic novel panel timings')
        comic_audio.verify(comic_audio.sources(disc,pages),pages)
        verify_animations(disc,campaign)
        verify_effects(disc,campaign)
        verify_lights(disc,campaign)
    validate(campaign)


def copy_campaign(files, target):
    """Write a campaign folder, complete or not at all."""
    stage = target.with_name(target.name+'.partial')
    if stage.exists(): shutil.rmtree(stage)
    stage.mkdir(parents=True)
    for name, source in files.items():
        copy = stage/name
        copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, copy)
        if copy.stat().st_size != source.stat().st_size: raise ValueError('Copied size mismatch: '+name)
    if target.exists(): shutil.rmtree(target)
    stage.replace(target)


def package_prepared(root, native, campaign, destination, locale, disc=None):
    from build_image import pack_3dsx
    validate_assets(native, campaign, locale, disc)
    manifest = json.loads((root/'installer/code.json').read_text())
    from bundle_builder_code import source_hash
    if manifest.get('source_sha256') != source_hash(root):
        raise ValueError('The engine bundle does not match these sources. Download a complete current installer ZIP.')
    engine = manifest['languages'][locale]
    mini = f'MaxPayn3DS-Mini-{locale.upper()}.cia'
    if set(engine['files']) != {'engine.bin', 'maxpayne.smdh', mini}:
        raise ValueError('Missing or unexpected engine files. Extract a complete current installer ZIP.')
    for name, expected in engine['files'].items():
        path = root/'installer/code'/locale/name
        if sha256(path) != expected: raise ValueError('Engine checksum mismatch: '+name)
    files = {f.relative_to(native).as_posix(): f for f in native.rglob('*') if f.is_file() and f.suffix != '.partial'}
    # The program alone is the 3DSX. Each version of the game has a folder beside
    # it with its basic resources and its maps, so both can be on one SD card.
    data = destination/('pc' if (campaign/'part1_level1.mpc').is_file() else 'xbox')
    levels = {}
    for f in campaign.rglob('*'):
        relative = f.relative_to(campaign)
        if f.is_file() and f.suffix != '.partial' and relative.parts[0] not in ('sounds','pages-reading','pages-readable','pages-captions'):
            levels[relative.as_posix()] = f
    data.mkdir(parents=True, exist_ok=True)
    print('Building and verifying the game files. This can take a few minutes...', flush=True)
    copy_campaign(levels, data/'campaign')
    code = root/'installer/code'/locale/'engine.bin'
    pack_3dsx(files,data/'basic.dat',code)
    # Left by earlier installers, which put the maps here.
    if (destination/'campaign').exists(): shutil.rmtree(destination/'campaign')
    # Use one SD filename even if the player switches languages on a rerun.
    for name, target in [('engine.bin', 'maxpayne.3dsx'), ('maxpayne.smdh', 'maxpayne.smdh'), (mini, 'MaxPayn3DS-Mini.cia')]:
        temp = destination/(target+'.partial')
        shutil.copyfile(root/'installer/code'/locale/name, temp)
        temp.replace(destination/target)
    return destination


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[1])
    p.add_argument('--disc', type=Path, help='Max Payne folder of the Windows version, or an already extracted Xbox disc')
    p.add_argument('--image', type=Path, help='Xbox ISO/XISO/MDF (otherwise auto-detect beside launcher)')
    p.add_argument('--prepared', nargs=2, type=Path, metavar=('NATIVE','CAMPAIGN'), help='Use previously converted private assets (advanced)')
    p.add_argument('--language', choices=('auto','en','ru'), default='auto')
    p.add_argument('--check-tools', action='store_true', help='Check installer dependencies without game data')
    args = p.parse_args(argv); root = args.root.resolve(); private = root/'.installer'
    private.mkdir(exist_ok=True)
    if not (args.check_tools or args.prepared or args.disc or args.image):
        args.disc=source_folder(root)
        if not args.disc: args.image=source_image(root)
    # Only the developer's local prepared-assets check skips downloading tools.
    if not args.prepared or args.check_tools: prepare_tools(root, private)
    if args.check_tools:
        check_tools(); return
    from xbox_disc import is_pc, revision, language
    os.environ['MP_LANG'] = args.language
    if args.prepared:
        native, campaign = (x.resolve() for x in args.prepared)
        locale = (campaign/'language.txt').read_text().strip()
        disc = args.disc.resolve() if args.disc else None
    else:
        if args.disc and is_pc(args.disc.resolve()):
            disc, source_id = prepare_folder(args.disc.resolve(), private)
        elif args.disc:
            disc = args.disc.resolve();revision(disc)
            print('Checking extracted disc...',flush=True);source_id=disc_fingerprint(disc)
        else:
            image = args.image.resolve() if args.image else source_image(root)
            if image.suffix.lower() not in IMAGE_TYPES: raise ValueError('Choose an Xbox ISO, XISO or MDF')
            print('Checking image...', flush=True); source_id = sha256(image)
            disc = private/'discs'/source_id[:16]
            if not (disc/'.extracted').is_file():
                if shutil.disk_usage(private).free < 12 << 30:
                    raise ValueError('At least 12 GiB free space is needed for the first conversion.')
                from extract_xiso import extract
                stage = disc.with_name(disc.name+'.partial')
                if stage.exists(): shutil.rmtree(stage)
                extract(image, stage)
                (stage/'.extracted').write_text(source_id+'\n')
                if disc.exists(): shutil.rmtree(disc)
                stage.replace(disc)
        revision_name = revision(disc)
        if revision_name == 'compatible':
            from pack_animation_timing import action_ids_from_disc
            action_ids_from_disc(disc)
            print('Additional Xbox revision: animation layout and action IDs verified.', flush=True)
        locale = language(disc)
        os.environ['MP_LANG'] = locale
        print(f'{"Windows copy" if revision_name == "PC" else "Xbox disc: "+revision_name}, language: {locale}', flush=True)
        work = private/'work'/(source_id[:16]+'-'+converter_fingerprint(root)[:10]+'-'+locale)
        source, native, campaign = (work/x for x in ('source','native','campaign'))
        work.mkdir(parents=True, exist_ok=True)
        for index, (label, script, *arguments) in enumerate(conversion_steps(disc, source, native, campaign),1):
            marker = work/(script+'.done')
            if marker.exists(): print('Already prepared: '+label, flush=True); continue
            print(f'[{index}/20] {label}', flush=True)
            with (private/'install.log').open('a', encoding='utf-8') as log:
                command = [sys.executable, '-u', root/'scripts'/script, *map(str,arguments)]
                names={x['id'] for x in json.loads((source/'levels.json').read_text())} if (source/'levels.json').exists() else set()
                count=0
                with subprocess.Popen(command,cwd=root,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                                      text=True,encoding='utf-8',errors='replace') as process:
                    for line in process.stdout:
                        log.write(line);log.flush()
                        if line.split() and line.split()[0] in names:
                            count+=1
                            if count%10==0 or count==len(names):print(f'  {label}: {count}/{len(names)} maps',flush=True)
                    status=process.wait()
            if status: raise RuntimeError(label+' failed. See .installer/install.log; rerun the installer to resume.')
            marker.write_text('ok\n')
    output = package_prepared(root, native, campaign, root/'installed/3ds/maxpayne', locale, disc)
    print('\nReady! Copy the 3ds folder from '+str(output.parents[1])+' to the ROOT of your SD card.\n'
          'Keep your saves and settings on the SD card.\n'
          f'Launch via HBL or install /3ds/maxpayne/MaxPayn3DS-Mini.cia ({locale.upper()}) '
          'with FBI for HOME Menu. Reinstall Mini after updates.', flush=True)


if __name__ == '__main__':
    try: main()
    except Exception as error:
        print('\nInstallation failed: '+str(error), file=sys.stderr, flush=True)
        raise SystemExit(1)
