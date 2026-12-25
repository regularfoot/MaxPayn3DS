"""Material channels and alpha-test thresholds from the same disc as the level."""
from dataclasses import dataclass
from functools import lru_cache
import re

from pack_native import member
from triangulate import triangulate


def trail_corner(face):
    # The second nightmare labels the tops of the curved platforms as graffiti.
    # Only the actual tread is walkable. The wider animated blood overlay
    # hangs over the edge, and some stretches deliberately end in open air.
    mat = face.material
    return (mat.category_name.casefold() == 'graffiti'
            and mat.material_name.replace('\\', '/').rsplit('/', 1)[-1].casefold()
            == 'blood_dragstain03_corner_128x128.jpg' and face.normal[1] > .99)


def static_category(face):
    # Match the adjoining straight sections for depth, contacts and footsteps.
    return 'externalwall' if trail_corner(face) else face.material.category_name.lower()


def static_triangles(level):
    """Emit geometry and surface tags in identical order for MPC and SURF."""
    categories = {}
    missing = {}
    for mesh in level.static_meshes.static_meshes:
        mid = mesh.static_mesh_id
        categories[mid] = {}
        for face in mesh.polygons.polygons:
            categories[mid][face.id] = static_category(face)
            if categories[mid][face.id] != face.material.category_name.lower():
                missing[mid, face.id] = mesh, face

    vertices = level.bsp.vertices.vertices
    for polygon in level.bsp.polygons.polygons:
        mid = polygon.static_mesh_id
        missing.pop((mid, polygon.polygon_id), None)
        category = categories.get(mid, {}).get(polygon.polygon_id, 'default')
        points = [(v.x, v.y, v.z) for v in vertices[polygon.vertex_idx:polygon.vertex_idx + polygon.num_vertices]]
        for a, b, c in triangulate(points):
            yield mid, points[a], points[b], points[c], polygon.normal.y, category

    # Preserve the source outline and elevation. Never span a gap between
    # separate platforms or duplicate a face already supplied by the BSP.
    for (mid, fid), (mesh, face) in missing.items():
        first = face.texture_vertex_idx
        corners = mesh.texture_vertices.texture_vertices[first:first + face.num_vertices]
        vertices = mesh.vertices.vertices
        points = [(v.x, v.y, v.z) for v in (vertices[c.vertex_idx] for c in corners)]
        for a, b, c in triangulate(points):
            yield mid, points[a], points[b], points[c], face.normal[1], categories[mid][fid]


def projected_light(category, name):
    # These decals store emitted light in RGB with an opaque black backdrop.
    # Leave ordinary signs and the alpha-masked neon variant alone.
    return category == 'graffiti' and name.replace('\\', '/').rsplit('/', 1)[-1].casefold() in (
        'stainedglasslight_64x128.jpg', 'neon-restaurant-liz-cab_b-dark.jpg',
    )


def volumetric_material(name):
    # Original spotlight atlases: HALO03 is the subway/hotel beam; both VOLU
    # spellings occur on the nightclub cone, including its red side surfaces.
    name = name.replace('\\', '/').rsplit('/', 1)[-1].casefold()
    return name == 'halo03.jpg' or name.startswith(('light_volumetric', 'light_volun_'))


def volumetric_mesh(mesh, rules):
    # A single authored cone includes coloured sides and a BLACK end cap.
    # Treat those as one light volume. Do not apply this to solid lamp housings
    # or mixed room geometry merely because they share a texture name.
    faces = mesh.polygons.polygons
    # Exported cone objects can have the global bullet-collision switch set;
    # their material channels still explicitly disable all actual collisions.
    return (any(volumetric_material(p.material.material_name) for p in faces)
            and all(rules[p.material.category_name.casefold()].channels == 0 for p in faces))


@dataclass(frozen=True)
class MaterialRule:
    channels: int
    draw: bool
    blend: bool
    depth_write: bool
    alpha_reference: int


@lru_cache(None)
def material_rules(archives):
    text = member(archives/'x_data.ras', 'data/database/materials.txt').decode('latin1')
    text = re.sub(r'//[^\n]*', '', text)
    constants = dict(re.findall(r'^\s*#define\s+(\w+)\s+(\d+)\b', text, re.M))
    parts = re.split(r'(?m)^\s*\[(\w+)\]', text)
    rules = {}
    for name, block in zip(parts[1::2], parts[2::2]):
        values = dict(re.findall(r'(\w+)\s*=\s*([^;\s]+)\s*;', block))
        def flag(key):
            return {'TRUE': True, 'FALSE': False}[values[key].upper()]
        channels = sum((1 << i) for i, key in enumerate(('CharacterCollides', 'SmallProjectileCollides',
                       'BigProjectileCollides', 'SmallProjectilePenetrates')) if flag(key))
        ref = values['AlphaReference']
        rules[name.casefold()] = MaterialRule(channels, flag('DrawPolygons'), flag('BlendedAlphaTest'),
                                               flag('WritesZBuffer'), int(constants.get(ref, ref)))
    return rules
