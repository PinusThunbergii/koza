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
