"""Read KF2 primitive-local geometry without losing later material groups."""
from pathlib import Path
from tempfile import TemporaryDirectory

TOPOLOGY_VERSION = 'KF2 primitive bases v1\n'


def primitive_triangles(vertex_counts, triangle_counts, indices, uv_counts=None):
    """Validate SDK-rebased indices and retain each primitive's UV/material base."""
    uv_counts = vertex_counts if uv_counts is None else uv_counts
    if (not vertex_counts or len(vertex_counts) != len(triangle_counts)
            or len(uv_counts) != len(vertex_counts)
            or any(n < 0 for n in (*vertex_counts, *triangle_counts, *uv_counts))
            or sum(triangle_counts) * 3 != len(indices)):
        raise ValueError('Invalid KF2 primitive ranges')
    faces = []
    vertex_base = uv_base = cursor = 0
    for material, (vertices, triangles, uvs) in enumerate(zip(vertex_counts, triangle_counts, uv_counts, strict=True)):
        for _ in range(triangles):
            positions = tuple(indices[cursor:cursor + 3])
            local = tuple(i - vertex_base for i in positions)
            if any(i < 0 or i >= vertices or i >= uvs for i in local):
                raise ValueError('KF2 triangle crosses its primitive vertex/UV range')
            faces.append((positions, tuple(uv_base + i for i in local), material))
            cursor += 3
        vertex_base += vertices
        uv_base += uvs
    return tuple(faces)


def read_model(data, document=None):
    # Dade reads the material library and legacy skin topology. Its packed
    # reader flattens the index buffer without the per-primitive base offsets.
    from dade.maxpayne.model import read_model as read_legacy
    from dade.maxpayne.typing import ModelFace
    model = read_legacy(data)
    if document is None:
        from max_payne_sdk.max_kf2 import MaxKF2Reader
        with TemporaryDirectory() as temp:
            path = Path(temp) / 'model.kf2'
            path.write_bytes(data)
            document = MaxKF2Reader().parse(path)
    meshes = []
    for mesh, source in zip(model.meshes, document.meshes, strict=True):
        if source.version != 2:
            meshes.append(mesh)
            continue
        geometry, polygons = source.geometry, source.polygons
        if not source.uv_mapping or source.polygon_material is None:
            raise ValueError('Packed KF2 mesh requires UV and material primitives')
        uv = source.uv_mapping[0]
        materials = tuple(source.polygon_material.name)
        if (sum(geometry.vertices_per_primitive) != len(geometry.vertices)
                or sum(uv.coordinates_per_primitive) != len(uv.coordinates)
                or len(materials) != len(geometry.vertices_per_primitive)):
            raise ValueError('KF2 primitive pools do not match their mesh')
        faces = primitive_triangles(geometry.vertices_per_primitive,
                                    polygons.polygons_per_primitive,
                                    polygons.polygons_indices,
                                    uv.coordinates_per_primitive)
        meshes.append(mesh._replace(
            coords=tuple(tuple(v[:2]) for v in uv.coordinates),
            materials=materials,
            faces=tuple(ModelFace(positions, coords, material) for positions, coords, material in faces)))
    return model._replace(meshes=tuple(meshes))
