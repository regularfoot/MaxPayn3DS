"""Synthetic KF2 primitive tables; no game files are needed."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from kf2_model import primitive_triangles


class PrimitiveTest(unittest.TestCase):
    def test_separate_material_and_uv_pools(self):
        faces = primitive_triangles([4, 5], [2, 1], [0, 1, 2, 0, 2, 3, 4, 6, 8], [6, 5])
        self.assertEqual(faces, (
            ((0, 1, 2), (0, 1, 2), 0), ((0, 2, 3), (0, 2, 3), 0),
            ((4, 6, 8), (6, 8, 10), 1)))

    def test_single_primitive_is_unchanged(self):
        self.assertEqual(primitive_triangles([3], [1], [2, 0, 1]), (((2, 0, 1), (2, 0, 1), 0),))

    def test_empty_primitive_keeps_material_number(self):
        self.assertEqual(primitive_triangles([0, 3], [0, 1], [0, 1, 2]), (((0, 1, 2), (0, 1, 2), 1),))

    def test_bad_ranges_fail_instead_of_drawing_another_part(self):
        for vertices, triangles, indices, uvs in [
                ([3, 3], [1, 1], [0, 1, 2, 0, 1, 2], None),
                ([3], [1], [-1, 0, 1], None),
                ([3], [1], [0, 1, 3], None),
                ([3], [1], [0, 1, 2], [2]),
                ([3], [2], [0, 1, 2], None),
                ([3], [1, 0], [0, 1, 2], None)]:
            with self.subTest(vertices=vertices, indices=indices), self.assertRaises(ValueError):
                primitive_triangles(vertices, triangles, indices, uvs)


if __name__ == '__main__':
    unittest.main()
