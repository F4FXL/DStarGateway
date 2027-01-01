# Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
# SPDX-License-Identifier: GPL-2.0-or-later

import json
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

from test_schema import ROOT, load_validator


class DashboardPublicationTest(unittest.TestCase):
    def test_wire_payloads(self):
        """Check the JSON received by the simulated broker, including timestamps."""
        validator = load_validator()
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "dashboard.xml"
            subprocess.run([
                "./dstargateway_tests",
                "--gtest_filter=MQTTConnectionTest.Dashboard*",
                "--gtest_output=xml:" + str(report),
            ], cwd=ROOT / "Tests", check=True)
            results = ET.parse(report)

        # A stale binary built without MQTT can run zero tests successfully.
        seen = set()
        for case in results.iter("testcase"):
            for prop in case.findall("./properties/property"):
                name = prop.get("name", "")
                if not name.startswith("mqtt_payload_"):
                    continue
                with self.subTest(test=case.get("name"), publication=name):
                    event = json.loads(prop.attrib["value"])
                    validator.validate(event)
                    if "status" in event:
                        seen.add(event["status"]["message"])
                    else:
                        seen.add(event["link"]["action"])

        expected = {"DStarGateway is starting", "DStarGateway is stopping",
                    "linking", "relinking", "unlinked", "failed"}
        self.assertFalse(expected - seen,
                         f"Missing MQTT events: {sorted(expected - seen)}. "
                         "Check the dashboard tests and rebuild with USE_MQTT=1.")


if __name__ == "__main__":
    unittest.main(verbosity=2)
