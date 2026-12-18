import io
import unittest

from output_trace import analyze

HEADER = "time_s,left_v,right_v\n"
TRACE = HEADER + "".join(f"{i},{l},{r}\n" for i, (l, r) in enumerate([
    (0, 0), (0, 0), (-0.2, 0.1), (0.1, 0.2), (0.01, -0.02), (0.03, -0.02),
    (0, -0.4), (0.1, 0.3), (0, 0), (0, 0)]))
CUTS = (2, 4, 6, 8)


class OutputTraceTest(unittest.TestCase):
    def test_events(self):
        result = analyze(io.StringIO(TRACE), CUTS)
        self.assertEqual(result["max_step_s"], 1)
        data = result["windows"]
        self.assertEqual(data["startup"]["left"]["signed_peak_v"], -0.2)
        self.assertEqual(data["shutdown"]["right"]["peak_time_s"], 6)
        self.assertAlmostEqual(data["shutdown"]["right"]["peak_to_peak_v"], 0.7)
        self.assertAlmostEqual(data["steady"]["left"]["mean_v"], 0.02)
        self.assertAlmostEqual(data["steady"]["right"]["mean_v"], -0.02)

    def test_baseline_and_limits(self):
        trace = TRACE.replace("0,0,0", "0,0.01,-0.02", 1)
        result = analyze(io.StringIO(trace), CUTS, max_gap_s=1, rails_v=(0.3, 0.5),
                         require_variation=True)
        steady = result["windows"]["steady"]
        self.assertAlmostEqual(steady["left"]["mean_v"], 0.02)
        self.assertAlmostEqual(steady["left"]["mean_change_v"], 0.015)
        self.assertAlmostEqual(steady["right"]["mean_change_v"], -0.01)
        self.assertEqual(result["checks"]["max_gap_s"], 1)

    def test_invalid_limits(self):
        for value in (0, -1, float("nan"), float("inf")):
            with self.assertRaises(ValueError):
                analyze(io.StringIO(TRACE), CUTS, max_gap_s=value)
            with self.assertRaises(ValueError):
                analyze(io.StringIO(TRACE), CUTS, rails_v=(1, value))
        for rails in ((), (1,), (1, 1, 1)):
            with self.assertRaises(ValueError):
                analyze(io.StringIO(TRACE), CUTS, rails_v=rails)

    def test_gap_across_window_boundary(self):
        trace = TRACE.replace("2,-0.2", "2.5,-0.2")
        with self.assertRaisesRegex(ValueError, "gap.*line 4"):
            analyze(io.StringIO(trace), CUTS, max_gap_s=1.25)

    def test_reaches_rail(self):
        for limits, side in (((0.2, 1), "left"), ((1, 0.4), "right"), ((1, 0.25), "right")):
            with self.assertRaisesRegex(ValueError, side):
                analyze(io.StringIO(TRACE), CUTS, rails_v=limits)

    def test_constant_channel(self):
        trace = HEADER + "".join(f"{i},{i},0.01\n" for i in range(10))
        analyze(io.StringIO(trace), CUTS)
        with self.assertRaisesRegex(ValueError, "right is constant"):
            analyze(io.StringIO(trace), CUTS, require_variation=True)

    def test_bad_inputs(self):
        for invalid in ("", TRACE[1:], TRACE + "10,nan,0\n", TRACE + "10,0\n",
                        TRACE + "9,0,0\n", TRACE + "8,0,0\n", TRACE.split("9,")[0]):
            with self.assertRaises(ValueError):
                analyze(io.StringIO(invalid), CUTS)
        for invalid in ((2, 2, 4, 6), (2, 4, 6, 6.1), (2, 4, 6, float("inf"))):
            with self.assertRaises(ValueError):
                analyze(io.StringIO(TRACE), invalid)


if __name__ == "__main__":
    unittest.main()
