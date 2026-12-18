"""Offline profile isolation tests. No PipeWire or ALSA access."""
import unittest
from unittest.mock import patch
import koza_profile as profile


class ProfileTests(unittest.TestCase):
    def setUp(self):
        self.device = dict(index=4, name="Koza_Duplex", active_profile="duplex",
                           profiles={profile.OUTPUT: dict(available=True, sinks=1, sources=0)})
        self.calls = []
        self.lookup = self.enterContext(patch.object(profile, "find_card", side_effect=lambda _: self.device.copy()))
        self.status = self.enterContext(patch.object(profile.Path, "read_text", return_value="closed"))
        self.enterContext(patch.object(profile.subprocess, "run", side_effect=self.change))

    def change(self, command, **kwargs):
        self.assertEqual(command[:3], ["pactl", "set-card-profile", "Koza_Duplex"])
        self.calls.append(command[3])
        self.device["active_profile"] = command[3]

    def test_restore_on_error(self):
        with self.assertRaisesRegex(RuntimeError, "player"):
            with profile.output_only("2"):
                self.assertEqual(self.device["active_profile"], profile.OUTPUT)
                raise RuntimeError("player")
        self.assertEqual(self.calls, [profile.OUTPUT, "duplex"])

    def test_busy(self):
        self.status.return_value = "running"
        with self.assertRaisesRegex(RuntimeError, "busy"):
            with profile.output_only("2"):
                self.fail()
        self.assertEqual(self.calls, [profile.OUTPUT, "duplex"])

    def test_replacement(self):
        with self.assertRaisesRegex(RuntimeError, "changed"):
            with profile.output_only("2"):
                self.device["index"] += 1
        self.assertEqual(self.calls, [profile.OUTPUT])

    def test_already_isolated(self):
        self.device["active_profile"] = profile.OUTPUT
        with profile.output_only("2"):
            pass
        self.assertFalse(self.calls)


if __name__ == "__main__":
    unittest.main()
