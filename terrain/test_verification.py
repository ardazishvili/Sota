"""Verification follows rule coverage and preserves individual occurrences."""

import unittest

from terrain.verification import compare_findings


def result(*tiles, measured=0.4, status="checked"):
    rule = {"rule": "temperature_difference", "pass": "temperature", "status": status,
            "findings": [{"tiles": pair, "segments": [], "explanation": "gradient", "measured": measured}
                         for pair in tiles]}
    return {"case_id": "grid", "status": "completed", "steps": [{"rules": [rule]}]}


class VerificationTests(unittest.TestCase):
    def test_compare_locations_and_keep_duplicate_counts(self):
        old = result([1, 2], [1, 2], [2, 3])
        new = result([2, 1], [3, 4], measured=0.3)
        changes = compare_findings(old, new)
        self.assertEqual([change["status"] for change in changes], ["persistent", "resolved", "resolved", "new"])
        self.assertEqual(changes[0]["current"]["measured"], 0.3)

    def test_only_checked_rules_can_confirm_a_change(self):
        old = result([1, 2])
        for unavailable in (result(status="pending"), result(status="unavailable"),
                            {**result(), "status": "timeout"}, {**result(), "steps": []}):
            self.assertEqual(compare_findings(old, unavailable)[0]["status"], "unverified")
            self.assertEqual(compare_findings(unavailable, old)[0]["status"], "unverified")

    def test_segment_direction_and_step_matter(self):
        old = result([])
        new = result([])
        old["steps"][0]["rules"][0]["findings"][0]["segments"] = [[1, 2]]
        new["steps"][0]["rules"][0]["findings"][0]["segments"] = [[2, 1]]
        self.assertEqual([item["status"] for item in compare_findings(old, new)], ["resolved", "new"])
        new["steps"].insert(0, result()["steps"][0])
        self.assertEqual([item["status"] for item in compare_findings(old, new)], ["resolved", "unverified"])
