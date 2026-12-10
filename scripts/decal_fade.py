"""Bake soft outer edges for floating blood surfaces from the user's level."""
from collections import defaultdict
from dataclasses import dataclass
from io import BytesIO
import math

import numpy as np
from PIL import Image

from triangulate import triangulate


def basename(name):
    return name.replace('\\', '/').rsplit('/', 1)[-1].casefold()


def _cross(a, b):
    return a[0]*b[1]-a[1]*b[0]


def _inside(point, polygon):
    x, y = point
    result = False
    for a, b in zip(polygon, np.roll(polygon, -1, axis=0)):
        if (a[1] > y) != (b[1] > y):
            result ^= x < a[0]+(y-a[1])*(b[0]-a[0])/(b[1]-a[1])
    return result


def _cuts(a, b, c, d):
    arm, side, delta = b-a, d-c, c-a
    determinant = _cross(arm, side)
    if abs(determinant) > 1e-10:
        t, u = _cross(delta, side)/determinant, _cross(delta, arm)/determinant
        return [t] if 0 < t < 1 and -1e-7 <= u <= 1+1e-7 else []
    if abs(_cross(delta, arm)) > 1e-7:
        return []
    length = float(arm @ arm)
    return [t for t in (float((c-a) @ arm)/length, float((d-a) @ arm)/length) if 0 < t < 1]


def outer_edges(polygons, neighbours):
    """Remove triangle seams and the openings where a narrow tread joins."""
    edges = defaultdict(list)
    for polygon in polygons:
        for a, b in zip(polygon, np.roll(polygon, -1, axis=0)):
            key = tuple(sorted((tuple(np.round(a, 5)), tuple(np.round(b, 5)))))
            if key[0] != key[1]:
                edges[key].append((a, b))
    result = []
    for copies in edges.values():
        if len(copies) != 1:
            continue
        a, b = copies[0]
        normal = np.array([a[1]-b[1], b[0]-a[0]])
        normal *= .001/math.hypot(*normal)
        cuts = [0., 1.]
        for polygon in neighbours:
            for c, d in zip(polygon, np.roll(polygon, -1, axis=0)):
                cuts.extend(_cuts(a, b, c, d))
        cuts = sorted(set(round(t, 9) for t in cuts))
        for start, end in zip(cuts, cuts[1:]):
            if end-start < 1e-7:
                continue
            midpoint = a+(b-a)*((start+end)*.5)
            left = any(_inside(midpoint+normal, p) for p in neighbours)
            right = any(_inside(midpoint-normal, p) for p in neighbours)
            if left != right:
                result.append((a+(b-a)*start, a+(b-a)*end))
    return result


def edge_alpha(x, z, edges, neighbours, width=.2):
    distance = np.full(x.shape, np.inf)
    for a, b in edges:
        delta = b-a
        t = np.clip(((x-a[0])*delta[0]+(z-a[1])*delta[1])/float(delta @ delta), 0, 1)
        distance = np.minimum(distance, (x-a[0]-t*delta[0])**2+(z-a[1]-t*delta[1])**2)
    inside = np.zeros(x.shape, dtype=bool)
    for polygon in neighbours:
        current = np.zeros(x.shape, dtype=bool)
        for a, b in zip(polygon, np.roll(polygon, -1, axis=0)):
            if abs(b[1]-a[1]) > 1e-10:
                current ^= ((a[1] > z) != (b[1] > z)) & (x < a[0]+(z-a[1])*(b[0]-a[0])/(b[1]-a[1]))
        inside |= current
    t = np.clip(np.sqrt(distance)/width, 0, 1)
    return np.rint(np.where(inside, t*t*(3-2*t), 0)*255).astype('u1')


@dataclass
class FadeChart:
    key: tuple
    image: Image.Image
    low: np.ndarray
    span: np.ndarray

    def uv(self, points):
        return (np.asarray(points)[:, [0, 2]]-self.low)/self.span


def _sample(image, uv):
    image = np.asarray(image.convert('RGB'), dtype=float)
    height, width = image.shape[:2]
    xy = np.clip(uv*np.array([width, height])-.5, [0, 0], [width-1, height-1])
    first = np.floor(xy).astype(int)
    last = np.minimum(first+1, [width-1, height-1])
    weight = (xy-first)[..., None]
    a = image[first[..., 1], first[..., 0]]*(1-weight[..., 0, :])+image[first[..., 1], last[..., 0]]*weight[..., 0, :]
    b = image[last[..., 1], first[..., 0]]*(1-weight[..., 0, :])+image[last[..., 1], last[..., 0]]*weight[..., 0, :]
    return a*(1-weight[..., 1, :])+b*weight[..., 1, :]


def blood_edge_charts(mesh):
    # These horizontal, nonphysical sheets define the nightmare puddles.
    # Their clipped JPG regions retain visible red at the polygon boundary.
    records = []
    for face in mesh.polygons.polygons:
        name = basename(face.material.material_name)
        if face.normal[1] < .99 or not name.startswith('blood'):
            continue
        corners = mesh.texture_vertices.texture_vertices[face.texture_vertex_idx:face.texture_vertex_idx+face.num_vertices]
        points = np.array([(v.x, v.y, v.z) for v in (mesh.vertices.vertices[c.vertex_idx] for c in corners)])
        if np.ptp(points[:, 1]) > .001:
            continue
        target = name == 'bloodflow01_256x128.jpg' and face.material.category_name.casefold() == 'graffiti'
        records.append((face, points, corners, target))
    targets = [i for i, row in enumerate(records) if row[3]]
    parent = {i: i for i in targets}

    def root(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    shared = {}
    for i in targets:
        points = records[i][1]
        for a, b in zip(points, np.roll(points, -1, axis=0)):
            key = tuple(sorted((tuple(np.round(a, 5)), tuple(np.round(b, 5)))))
            if key in shared:
                parent[root(i)] = root(shared[key])
            shared[key] = i
    components = defaultdict(list)
    for i in targets:
        components[root(i)].append(i)
    charts = {}
    lights = {}
    for component in components.values():
        points = np.concatenate([records[i][1] for i in component])
        low, high = points[:, [0, 2]].min(axis=0), points[:, [0, 2]].max(axis=0)
        neighbours = [p[:, [0, 2]] for _, p, _, _ in records
                      if abs(p[:, 1].mean()-points[:, 1].mean()) < .03
                      and np.all(p[:, [0, 2]].max(axis=0) >= low-.21)
                      and np.all(p[:, [0, 2]].min(axis=0) <= high+.21)]
        edges = outer_edges([records[i][1][:, [0, 2]] for i in component], neighbours)
        if not edges:
            continue
        low, high = low-.21, high+.21
        span = high-low
        size = tuple(1 << max(3, min(6, math.ceil(math.log2(max(8, value*16))))) for value in span)
        z, x = np.indices(size[::-1], dtype=float)
        grid = np.stack((low[0]+(x+.5)*span[0]/size[0], low[1]+(z+.5)*span[1]/size[1]), axis=-1)
        rgba = np.empty((*x.shape, 4), dtype='u1')
        best = np.full(x.shape, np.inf)
        for i in component:
            face, p, corners, _ = records[i]
            light = face.lightmap
            if light and light.id not in lights:
                lights[light.id] = Image.open(BytesIO(light.data)).convert('RGB')
            image = lights[light.id] if light else Image.new('RGB', (8, 8), 'white')
            uv = np.array([(c.lightmap_uv.u, c.lightmap_uv.v) for c in corners])
            for triangle in triangulate(p):
                at = list(triangle)
                inverse = np.linalg.inv(np.column_stack((p[at][:, [0, 2]], np.ones(3))))
                weights = np.concatenate((grid, np.ones((*x.shape, 1))), axis=-1) @ inverse
                metric = np.maximum(0, -weights.min(axis=-1))
                use = metric < best
                color = _sample(image, weights @ uv[at])
                rgba[use, :3] = np.rint(color[use]).astype('u1')
                best[use] = metric[use]
        rgba[..., 3] = edge_alpha(grid[..., 0], grid[..., 1], edges, neighbours)
        chart = FadeChart(('blood-edge', mesh.static_mesh_id, min(records[i][0].id for i in component)),
                          Image.fromarray(rgba), low, span)
        for i in component:
            charts[records[i][0].id] = chart
    return charts
