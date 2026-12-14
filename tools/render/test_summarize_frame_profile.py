import unittest

from summarize_frame_profile import summarize


def frame(serial, name="battle-view"):
    return dict(frame=serial, gpu_ms=serial, cpu_frame_ms=5, begin_wait_ms=0, present_ms=1,
                dropped_spans=0, spans=[dict(name=name, parent=-1, gpu_ms=1, cpu_ms=2)])


def capture(*frames):
    return dict(schema="phlosion-render-phases-v1", api="test", frames=frames,
                invalid_frames=0, dropped_frames=0)


class FrameProfileTest(unittest.TestCase):
    def test_fixed_window_keeps_original_serials(self):
        data = capture(frame(1, "field-view"), frame(4), frame(3), frame(2))
        data["frames"][0]["dropped_spans"] = 1
        report = summarize(data, warmup=1, samples=2, require_view="battle-view")
        self.assertEqual((report["first_frame"], report["last_frame"]), (2, 3))
        self.assertEqual(report["gpu_ms"]["median"], 2.5)
        self.assertEqual(report["phases"]["frame/battle-view"]["active_frames"], 2)
        filtered = summarize(data, view="battle-view", warmup=1, samples=2)
        self.assertEqual((filtered["first_frame"], filtered["last_frame"]), (3, 4))

    def test_fixed_window_rejects_gaps_cuts_and_lost_spans(self):
        for data in (capture(frame(2)), capture(frame(2), frame(4)),
                     capture(frame(2), frame(3, "field-view"), frame(4)),
                     capture(frame(2), frame(2), frame(3)),
                     capture(frame(2), dict(frame(3), dropped_spans=1))):
            with self.subTest(data=data), self.assertRaises(ValueError):
                summarize(data, warmup=1, samples=2, require_view="battle-view")

    def test_optional_frame_intervals_preserve_boundaries(self):
        old = summarize(capture(frame(1)), warmup=0)
        self.assertNotIn("fence_wait_ms", old)
        self.assertNotIn("gpu_interval_ms", old)
        data = capture(dict(frame(1), cpu_interval_ms=None, gpu_interval_ms=None,
                            fence_wait_ms=0, acquire_ms=0),
                       dict(frame(2, "field-view"), cpu_interval_ms=34, gpu_interval_ms=21,
                            fence_wait_ms=3, acquire_ms=2),
                       dict(frame(3), cpu_interval_ms=12, gpu_interval_ms=19,
                            fence_wait_ms=1, acquire_ms=0))
        report = summarize(data, warmup=0)
        self.assertEqual(report["cpu_interval_ms"]["samples"], 2)
        self.assertEqual(report["cpu_interval_ms"]["median"], 23)
        self.assertEqual(report["fence_wait_ms"]["median"], 1)
        self.assertEqual(report["acquire_ms"]["maximum"], 2)
        filtered = summarize(data, view="battle-view", warmup=0)
        self.assertEqual(filtered["gpu_interval_ms"]["samples"], 1)
        self.assertEqual(filtered["gpu_interval_ms"]["median"], 19)
        first = summarize(data, warmup=0, samples=1)
        self.assertEqual(first["cpu_interval_ms"], {"samples": 0})

    def test_reject_broken_timing_measurements(self):
        for invalid in (-1, float("nan"), float("inf"), False, "1"):
            with self.subTest(value=invalid), self.assertRaises(ValueError):
                summarize(capture(dict(frame(1), gpu_interval_ms=invalid)), warmup=0)
        for second in (frame(2), dict(frame(2), fence_wait_ms=None)):
            with self.assertRaises(ValueError):
                summarize(capture(dict(frame(1), fence_wait_ms=0), second), warmup=0)

    def test_cannot_filter_and_require_view_together(self):
        with self.assertRaises(ValueError):
            summarize(capture(frame(1)), view="field-view", require_view="battle-view")


if __name__ == "__main__":
    unittest.main()
