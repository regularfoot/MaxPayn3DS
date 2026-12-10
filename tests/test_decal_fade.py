"""Outer puddle edges fade without triangle seams or changed collision data."""
from copy import deepcopy
from io import BytesIO
from pathlib import Path
from types import SimpleNamespace as Node
import sys
import struct
import unittest

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'scripts'))
from decal_fade import blood_edge_charts, edge_alpha, outer_edges
from native_texture import texture, RGBA8


class EdgeTests(unittest.TestCase):
    def setUp(self):
        self.triangles = [np.array([[0., 0.], [4., 0.], [4., 4.]]),
                          np.array([[0., 0.], [4., 4.], [0., 4.]])]

    def test_outer_edges_and_triangle_seam(self):
        edges = outer_edges(self.triangles, self.triangles)
        self.assertEqual(len(edges), 4)
        x = np.array([[0., .05, .1, .2, 2., 4., 4.05]])
        alpha = edge_alpha(x, np.full(x.shape, 2.), edges, self.triangles)
        self.assertEqual(alpha.tolist(), [[0, 40, 128, 255, 255, 0, 0]])

    def test_attachment_keeps_an_open_join(self):
        strip = np.array([[4., 1.8], [8., 1.8], [8., 2.2], [4., 2.2]])
        neighbours = self.triangles+[strip]
        edges = outer_edges(self.triangles, neighbours)
        # A narrow tread joining the patch must keep its centre opaque.
        x = np.array([[4., 4., 4.]])
        z = np.array([[1., 2., 3.]])
        self.assertEqual(edge_alpha(x, z, edges, neighbours).tolist(), [[0, 255, 0]])

    def mesh(self, category='graffiti', normal=1.):
        stream = BytesIO()
        Image.new('RGB', (8, 8), (128, 64, 32)).save(stream, format='PNG')
        light = Node(id=0, data=stream.getvalue())
        vertices = [Node(x=x, y=3., z=z) for x, z in [(0, 0), (4, 0), (4, 4), (0, 4)]]
        indices = [0, 1, 2, 0, 2, 3]
        uv = [Node(vertex_idx=i, lightmap_uv=Node(u=vertices[i].x/4, v=vertices[i].z/4)) for i in indices]
        material = Node(material_name='X:\\TEXTURES\\BLOODFLOW01_256X128.JPG', category_name=category)
        faces = [Node(id=i, texture_vertex_idx=i*3, num_vertices=3, normal=[0, normal, 0],
                      material=material, lightmap=light) for i in range(2)]
        return Node(static_mesh_id=42, vertices=Node(vertices=vertices),
                    texture_vertices=Node(texture_vertices=uv), polygons=Node(polygons=faces))

    def test_chart_preserves_rgb_geometry_and_uv_boundaries(self):
        mesh = self.mesh()
        original = deepcopy(mesh)
        charts = blood_edge_charts(mesh)
        self.assertEqual(mesh, original)
        self.assertEqual(set(charts), {0, 1})
        self.assertIs(charts[0], charts[1])
        chart = charts[0]
        pixels = np.asarray(chart.image)
        self.assertTrue(np.all(pixels[..., :3] == [128, 64, 32]))
        self.assertEqual(chart.image.getchannel('A').getextrema(), (0, 255))
        self.assertTrue(any(0 < value < 255 for value in np.unique(pixels[..., 3])))
        self.assertLessEqual(max(chart.image.size), 64)
        uv = chart.uv([(0, 3, 0), (4, 3, 4)])
        self.assertTrue(np.all(uv[0] > 0) and np.all(uv[1] < 1))
        packed=texture(chart.image,lightmap=True,full_color=True)
        self.assertEqual(struct.unpack_from('<HHBBBB',packed)[2],RGBA8)

    def test_solid_or_sloping_surfaces_keep_original_rendering(self):
        self.assertEqual(blood_edge_charts(self.mesh('externalwall')), {})
        self.assertEqual(blood_edge_charts(self.mesh(normal=.9)), {})


if __name__ == '__main__':
    unittest.main()
