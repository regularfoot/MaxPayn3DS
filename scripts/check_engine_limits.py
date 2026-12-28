"""Check converted maps against the table sizes of the native engine, and show their memory use."""
import argparse
from pathlib import Path
import struct

# Keep in step with campaign_world.c, director.c, campaign_nav.c and campaign_world.h.
ROOMS, TEXTURES, PROPS, EXITS, SCRIPT_EXITS = 128, 1024, 512, 8, 256
SCRIPT = {'entities': 2047, 'events': 16383, 'clips': 8191, 'messages': 32767, 'strings': 16383, 'bytes': 512*1024-1}
NODES, EDGES, VERTICES, BATCHES = 65534, 499999, 240000, 4096
VERTEX_BYTES = 28


def world(path):
    data = path.read_bytes()
    magic, rooms, textures, start, props = struct.unpack_from('<4s4I', data)
    if magic != b'MPC1':
        raise ValueError(f'Not a campaign map: {path}')
    offsets = struct.unpack_from(f'<{rooms+textures+2}I', data, 36)
    result = dict(rooms=rooms, textures=textures, props=props, exits=0, vertices=0, room_vertices=0,
                  batches=0)
    for room in range(rooms):
        at = offsets[1+room]
        batches, _, exits, vertices = struct.unpack_from('<4I', data, at+64)
        result['exits'] = max(result['exits'], exits)
        result['batches'] = max(result['batches'], batches)
        result['room_vertices'] = max(result['room_vertices'], vertices)
        result['vertices'] += vertices
    result['texture_bytes'] = offsets[-1]-offsets[1+rooms]
    result['file'] = len(data)
    return result


def problems(folder, name):
    values = world(folder/(name+'.mpc'))
    script = struct.unpack_from('<6I', (folder/(name+'.evt')).read_bytes(), 4)
    nodes, edges = struct.unpack_from('<2I', (folder/(name+'.nav')).read_bytes(), 4)
    values.update(zip(SCRIPT, script), nodes=nodes, edges=edges)
    limits = dict(rooms=ROOMS, textures=TEXTURES, props=PROPS, exits=EXITS, room_vertices=VERTICES, batches=BATCHES,
                  nodes=NODES, edges=EDGES, **SCRIPT)
    return values, [f'{key} {values[key]} > {limit}' for key, limit in limits.items() if values[key] > limit]


def check(folder, report=False):
    failed = []
    for path in sorted(folder.glob('*.mpc')):
        values, bad = problems(folder, path.stem)
        failed += [f'{path.stem}: {text}' for text in bad]
        if report:
            print(f"{path.stem:16} rooms {values['rooms']:3} props {values['props']:3} exits {values['exits']} "
                  f"textures {values['textures']:4} ({values['texture_bytes']/2**20:5.1f} MB) "
                  f"vertices {values['vertices']:6} ({values['vertices']*VERTEX_BYTES/2**20:4.1f} MB) "
                  f"entities {values['entities']:4} events {values['events']:5} map {values['file']/2**20:5.1f} MB"
                  + (' TOO BIG: '+', '.join(bad) if bad else ''))
    if failed:
        raise ValueError('Maps exceed what the engine can load: '+'; '.join(failed))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('campaign', type=Path)
    check(parser.parse_args().campaign, True)
