import unittest

import numpy as np

from check_mesh_clearance import crossings, overlapping_bounds, triangle_mesh


class MeshClearanceTest(unittest.TestCase):
    def test_crossing_is_independent_of_triangle_winding(self):
        subject = np.asarray([(-1, -1, 0), (1, -1, 0), (0, 1, 0)], dtype=np.float64)
        crossing = np.asarray([(0, -.25, -.5), (0, .5, .5), (0, .25, -.5)], dtype=np.float64)
        for a in ((0, 1, 2), (0, 2, 1)):
            for b in ((0, 1, 2), (0, 2, 1)):
                with self.subTest(a=a, b=b):
                    left = triangle_mesh(subject, np.array([a]))
                    right = triangle_mesh(crossing, np.array([b]))
                    self.assertEqual(crossings(left, right, np), {
                        "triangle_pairs": 1, "subject_faces": 1,
                        "subject_face_bounds": {"min": [-1., -1., 0.], "max": [1., 1., 0.]}})

    def test_coplanar_faces_and_tangencies_do_not_count_as_crossings(self):
        subject = np.asarray([(-1, -1, 0), (1, -1, 0), (0, 1, 0)], dtype=np.float64)
        faces = np.array([[0, 1, 2]])
        test = triangle_mesh(subject, faces)
        for points in (subject * .5, subject + (0, 0, 1), subject + (2, 0, 0),
                       np.asarray([(0, 0, 0), (.2, .2, .7), (-.5, .3, .8)])):
            self.assertEqual(crossings(test, triangle_mesh(points, faces), np),
                             {"triangle_pairs": 0, "subject_faces": 0})

    def test_binned_bounds_match_exhaustive_overlap_without_duplicates(self):
        random = np.random.default_rng(73)
        for planar in (False, True):
            for _ in range(12):
                a = random.integers(-35, 35, size=(64, 3)) * .25
                b = random.integers(-35, 35, size=(35, 3)) * .25
                a_end = a + random.integers(0, 49, size=a.shape) * .125
                b_end = b + random.integers(0, 49, size=b.shape) * .125
                if planar:
                    a[:, 1] = b[:, 1] = a_end[:, 1] = b_end[:, 1] = .5
                expected = np.all((a[:, None, :] <= b_end) & (b <= a_end[:, None, :]), axis=2)
                actual = np.zeros_like(expected)
                for rows, columns in overlapping_bounds(a, a_end, b, b_end, np):
                    self.assertFalse(actual[rows, columns].any())
                    actual[rows, columns] = True
                np.testing.assert_array_equal(actual, expected)


if __name__ == "__main__":
    unittest.main()
