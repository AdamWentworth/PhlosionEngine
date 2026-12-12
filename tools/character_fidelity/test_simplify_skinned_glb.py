import os
from pathlib import Path
import tempfile
import unittest

import numpy as np

from glb_io import read_glb, write_glb
from simplify_skinned_glb import array, inputs, reduce_model, skin_metric
from transfer_glb_translation_track import transfer


def fixture():
    # A skinned grid and a separate tiny triangle sharing one material.
    position = np.array([(x / 8, y / 8, 0) for y in range(9) for x in range(9)] +
                        [(2, 0, 0), (2.01, 0, 0), (2, .01, 0)], dtype="f4")
    faces = []
    for y in range(8):
        for x in range(8):
            i = y * 9 + x
            faces.extend([i, i + 1, i + 9, i + 9, i + 1, i + 10])
    faces.extend([81, 82, 83])
    n = len(position)
    joints = np.tile(np.array([0, 1, 0, 0], dtype="u2"), (n, 1))
    weights = np.zeros((n, 4), dtype="f4")
    weights[:, 1] = np.clip(position[:, 0], 0, 1)
    weights[:, 0] = 1 - weights[:, 1]
    joints[1::2] = joints[1::2, ::-1]
    weights[1::2] = weights[1::2, ::-1]
    views, accessors, binary = [], [], bytearray()

    def add(values, kind, component=5126):
        binary.extend(b"\0" * (-len(binary) % 4))
        item = {"type": kind, "bufferView": len(views), "count": len(values), "componentType": component}
        accessors.append(item)
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": values.nbytes})
        binary.extend(values.tobytes())
        return len(accessors) - 1

    indices = add(np.array(faces, dtype="u2"), "SCALAR", 5123)
    attributes = {"POSITION": add(position, "VEC3"), "JOINTS_0": add(joints, "VEC4", 5123),
                  "WEIGHTS_0": add(weights, "VEC4"), "TEXCOORD_0": add(position[:, :2], "VEC2"),
                  "COLOR_0": add(np.full((n, 4), 255, dtype="u1"), "VEC4", 5121)}
    accessors[attributes["POSITION"]].update(min=position.min(axis=0).tolist(), max=position.max(axis=0).tolist())
    accessors[attributes["COLOR_0"]]["normalized"] = True
    times = add(np.array([0, 1], dtype="f4"), "SCALAR")
    accessors[times].update(min=[0], max=[1])
    motion = add(np.array([[0, 0, 0], [1, 2, 3]], dtype="f4"), "VEC3")
    rig = add(np.tile(np.eye(4, dtype="f4"), (2, 1, 1)), "MAT4")
    mesh = {"primitives": [{"attributes": attributes, "indices": indices, "material": 0}]}
    return {"asset": {"version": "2.0"}, "scenes": [{"nodes": [0, 1]}], "scene": 0,
            "nodes": [{"name": "panel", "mesh": 0, "skin": 0}, {"name": "root", "children": [2]},
                      {"name": "tip"}],
            "skins": [{"joints": [1, 2], "inverseBindMatrices": rig}],
            "meshes": [mesh], "materials": [{"alphaMode": "MASK"}],
            "animations": [{"name": "test", "samplers": [{"input": times, "output": motion}],
                            "channels": [{"sampler": 0, "target": {"node": 2, "path": "translation"}}]}],
            "buffers": [{"byteLength": len(binary)}], "bufferViews": views, "accessors": accessors}, binary


class SkinnedGlbTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.doc, self.data = fixture()
        self.node = self.doc["nodes"][0]
        self.primitive = self.doc["meshes"][0]["primitives"][0]
        self.source, self.output = self.root / "base.glb", self.root / "result.glb"
        self.plan = [{"nodes": ["panel"], "ratio": .4, "max_error": .05}]

    def test_weight_columns_and_locks(self):
        _, a, faces = inputs(self.doc, self.data, self.node, self.primitive)
        args = (a["POSITION"], faces, a["JOINTS_0"], a["WEIGHTS_0"])
        channels, locks, pieces = skin_metric(*args, 2)
        self.assertEqual(len(np.unique(pieces)), 2)
        self.assertTrue(locks[-3:].all())
        np.testing.assert_array_equal(channels[:81, 1], a["POSITION"][:81, 0])
        _, limited, _ = skin_metric(*args, 1)
        self.assertTrue(limited[:81].all())

    def test_invalid_inputs(self):
        for key, value in [("mode", 5), ("attributes", {}), ("indices", 1)]:
            with self.assertRaises(ValueError):
                inputs(self.doc, self.data, self.node, {**self.primitive, key: value})
        self.doc["materials"][0]["alphaMode"] = "BLEND"
        with self.assertRaises(ValueError):
            inputs(self.doc, self.data, self.node, self.primitive)
        self.doc["materials"][0]["alphaMode"] = "MASK"
        indices = array(self.doc, self.data, self.primitive["indices"])
        indices[0, 0] = 60000
        with self.assertRaises(ValueError):
            inputs(self.doc, self.data, self.node, self.primitive)

    def test_bad_vertex_data(self):
        for key, bad in (("POSITION", np.nan), ("TEXCOORD_0", np.inf), ("WEIGHTS_0", -.5), ("JOINTS_0", 2)):
            data = self.data.copy()
            array(self.doc, data, self.primitive["attributes"][key])[0, 0] = bad
            with self.subTest(key=key), self.assertRaises(ValueError):
                inputs(self.doc, data, self.node, self.primitive)
        with self.assertRaises(ValueError):
            inputs(self.doc, self.data, {**self.node, "skin": -1}, self.primitive)
        self.doc["accessors"][self.primitive["indices"]]["normalized"] = True
        with self.assertRaises(ValueError):
            inputs(self.doc, self.data, self.node, self.primitive)

    def test_translation_still_preserves_geometry_and_does_not_overwrite(self):
        write_glb(self.source, self.doc, self.data)
        original = self.source.read_bytes()
        output = self.doc["animations"][0]["samplers"][0]["output"]
        array(self.doc, self.data, output)[1, 1] = 7
        edited = self.root / "edited.glb"
        write_glb(edited, self.doc, self.data)
        self.assertEqual(transfer(original, edited.read_bytes(), "test", "tip", self.output), 2)
        result = self.output.read_bytes()
        doc, start = read_glb(result)
        self.assertEqual(result[start:start + len(self.data)], original[-len(self.data):])
        new = doc["animations"][0]["samplers"][0]["output"]
        self.assertEqual(array(doc, result[start:], new)[1, 1], 7)
        with self.assertRaises(FileExistsError):
            write_glb(self.source, self.doc, self.data)
        self.assertEqual(self.source.read_bytes(), original)

    @unittest.skipUnless(os.environ.get("PHLOSION_MESHOPTIMIZER_LIBRARY"), "needs meshoptimizer shared library")
    def test_cache_order_preserves_oriented_triangles_and_vertex_numbers(self):
        library = Path(os.environ["PHLOSION_MESHOPTIMIZER_LIBRARY"])
        write_glb(self.source, self.doc, self.data)
        plan = [{"nodes": ["panel"], "reorder_triangles": True}]
        row = reduce_model(self.source, self.output, plan, library)["primitives"][0]
        self.assertEqual(row["operation"], "reorder")
        self.assertEqual(row["vertices_before"], row["vertices_after"])
        result = self.output.read_bytes()
        doc, start = read_glb(result)
        before, _, old = inputs(self.doc, self.data, self.node, self.primitive)
        after, _, new = inputs(doc, result[start:], doc["nodes"][0], doc["meshes"][0]["primitives"][0])
        self.assertFalse(np.array_equal(old, new))
        self.assertEqual(sorted(old.tolist()), sorted(new.tolist()))
        for name in before:
            np.testing.assert_array_equal(before[name], after[name])
        for invalid in [False, 1, "yes"]:
            plan[0]["reorder_triangles"] = invalid
            with self.assertRaises(ValueError):
                reduce_model(self.source, self.root / "bad.glb", plan, library)

    @unittest.skipUnless(os.environ.get("PHLOSION_MESHOPTIMIZER_LIBRARY"), "needs meshoptimizer shared library")
    def test_reduction(self):
        library = Path(os.environ["PHLOSION_MESHOPTIMIZER_LIBRARY"])
        write_glb(self.source, self.doc, self.data)
        original = self.source.read_bytes()
        report = reduce_model(self.source, self.output, self.plan, library)
        other = self.root / "repeat.glb"
        self.assertEqual(reduce_model(self.source, other, self.plan, library), report)
        with self.assertRaises(FileExistsError):
            reduce_model(self.source, self.source, self.plan, library)
        self.assertEqual(self.source.read_bytes(), original)
        result = self.output.read_bytes()
        self.assertEqual(result, other.read_bytes())
        doc, start = read_glb(result)
        for key in ("skins", "animations", "nodes", "materials"):
            self.assertEqual(doc[key], self.doc[key])
        for index in (self.doc["skins"][0]["inverseBindMatrices"], self.doc["animations"][0]["samplers"][0]["output"]):
            np.testing.assert_array_equal(array(doc, result[start:], index), array(self.doc, self.data, index))
        before, _, old = inputs(self.doc, self.data, self.node, self.primitive)
        after, _, faces = inputs(doc, result[start:], doc["nodes"][0], doc["meshes"][0]["primitives"][0])
        self.assertLess(len(faces), len(old))
        self.assertEqual(len(np.unique(faces)), len(after["POSITION"]))
        self.assertEqual(len(after["POSITION"][after["POSITION"][:, 0] >= 2]), 3)
        by_position = {tuple(p): i for i, p in enumerate(before["POSITION"])}
        keep = [by_position[tuple(p)] for p in after["POSITION"]]
        for key, values in after.items():
            np.testing.assert_array_equal(values, before[key][keep])
        for bad in [self.plan * 2, [{**self.plan[0], "ratio": 1.1}], [{**self.plan[0], "nodes": ["missing"]}]]:
            with self.assertRaises(ValueError):
                reduce_model(self.source, self.root / "invalid.glb", bad, library)
        self.doc["meshes"].append({"primitives": [self.primitive]})
        shared = self.root / "shared.glb"
        write_glb(shared, self.doc, self.data)
        with self.assertRaisesRegex(ValueError, "shared accessor"):
            reduce_model(shared, self.root / "invalid.glb", self.plan, library)
        self.assertFalse((self.root / "invalid.glb").exists())


if __name__ == "__main__":
    unittest.main()
