# Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
# SPDX-License-Identifier: GPL-2.0-or-later

import json
import re
import unittest
from datetime import datetime
from itertools import product
from pathlib import Path

try:
    from jsonschema import Draft202012Validator, FormatChecker
except ImportError as error:
    raise SystemExit("MQTT tests require python3-jsonschema (jsonschema >= 4)") from error


ROOT = Path(__file__).resolve().parents[2]
TIMESTAMP = "2026-12-27T17:02:15.007Z"
FORMATS = FormatChecker()


@FORMATS.checks("date-time", raises=ValueError)
def valid_timestamp(value):
    # Debian packages may omit the optional RFC 3339 checker. The schema
    # enforces the wire format, while datetime rejects impossible dates.
    if isinstance(value, str):
        datetime.strptime(value, "%Y-%m-%dT%H:%M:%S.%fZ")
    return True


def load_validator():
    schema = json.loads((ROOT / "schema.json").read_text(encoding="utf-8"))
    Draft202012Validator.check_schema(schema)
    return Draft202012Validator(schema, format_checker=FORMATS)


class DashboardSchemaTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.validator = load_validator()

    def test_documentation(self):
        """Every JSON example in the MQTT guide must be a complete event."""
        guide = (ROOT / "docs/MQTT.md").read_text(encoding="utf-8")
        examples = re.findall(r"^```json[ \t]*\n(.*?)^```[ \t]*$", guide, re.M | re.S)
        self.assertTrue(examples, "No JSON examples found in the MQTT guide")
        for index, example in enumerate(examples, 1):
            with self.subTest(example=index):
                self.validator.validate(json.loads(example))

    def test_status(self):
        """The gateway reports startup and orderly shutdown."""
        for state in ("starting", "stopping"):
            self.validator.validate({"status": {
                "timestamp": TIMESTAMP, "message": "DStarGateway is " + state
            }})

    def test_links(self):
        """For reflectors, only linking and relinking carry a destination."""
        for protocol, reason in product(
                ("dcs", "dextra", "dplus", "loopback"),
                ("startup", "user", "timer", "established", None)):
            link = dict(timestamp=TIMESTAMP, repeater="F4FXL  B",
                        protocol=protocol, reflector="DCS208 B")
            if reason is None:
                link["action"] = "relinking"
            else:
                link.update(action="linking", reason=reason)
            with self.subTest(link=link):
                self.validator.validate({"link": link})

        for action, reasons in (("unlinked", ("startup", "user", "timer")),
                                ("failed", ("refused", "timer"))):
            for reason in reasons:
                with self.subTest(action=action, reason=reason):
                    self.validator.validate({"link": dict(
                        timestamp=TIMESTAMP, repeater="F4FXL  B", action=action, reason=reason
                    )})

    def test_invalid_events(self):
        """Reject ambiguous envelopes, missing fields and inconsistent link states."""
        status = dict(timestamp=TIMESTAMP, message="DStarGateway is starting")
        link = dict(timestamp=TIMESTAMP, repeater="F4FXL  B", action="linking",
                    reason="established", protocol="dcs", reflector="DCS208 B")
        dtg = dict(link, protocol="dtg", reflector="HAMTHNG")
        invalid = [
            {"link": dict(dtg, action="failed", reason="timer")},
            {"link": dict(dtg, reason="user")},
            {"link": dict(dtg, action="relinking", reason="startup")},
            {"link": dict(dtg, reflector="")},
            {"link": dict(link, action="failed", reason="closed")},
            {}, {"status": status, "link": link}, {"status": {"timestamp": TIMESTAMP}},
            {"status": dict(status, message="unknown")},
            {"status": dict(status, timestamp="2026-02-31T12:00:00.000Z")},
            {"status": dict(status, timestamp="2026-12-27T12:00:00Z")},
            {"link": dict(link, action="relinking")},  # reason must be absent
            {"link": dict(link, action="linked")},
            {"link": dict(link, protocol="unknown")},
            {"link": dict(link, reason="refused")},
            {"link": dict(link, repeater=42)},
            {"link": dict(link, unexpected=True)},
            {"link": dict(link, action="failed", reason="timer")},  # no destination
        ]
        for field in link:
            incomplete = link.copy()
            del incomplete[field]
            invalid.append({"link": incomplete})
        for event in invalid:
            with self.subTest(event=event):
                self.assertFalse(self.validator.is_valid(event), "Invalid MQTT event accepted")


if __name__ == "__main__":
    unittest.main(verbosity=2)
