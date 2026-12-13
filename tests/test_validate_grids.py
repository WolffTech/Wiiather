import io
import json
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch
from urllib.error import HTTPError

from tools import validate_grids as grids


def response(wfo, x, y):
    props = {"gridId": wfo, "gridX": x, "gridY": y}
    return io.BytesIO(json.dumps({"properties": props}).encode())


class GridTests(unittest.TestCase):
    def test_bundled_mappings(self):
        travel = grids.bundled_rows("travel")
        regional = grids.bundled_rows("regional")
        cities = [{"Name": name, "Latitude": "42.12341", "Longitude": "-83.98761",
                   "point": {"wfo": "BAD", "x": 1, "y": 2}} for name, *_ in reversed(travel)]
        name, lat, lon, wfo, x, y = regional[0]
        cities[0].update(Latitude=lat, Longitude=lon)
        with tempfile.TemporaryDirectory() as root:
            output = Path(root) / "datagenerators" / "output"
            output.mkdir(parents=True)
            source = output / "travelcities.json"
            source.write_text(json.dumps(cities))
            points = grids.bundled_grids(Path(root))
            self.assertEqual(sum(map(len, points.values())), len(travel) + len(regional))
            shared = points[f"{lat:.4f},{lon:.4f}"]
            self.assertIn((f"Regional {name}", f"{wfo}/{x},{y}"), shared)
            name, wfo, x, y = travel[-1]
            self.assertIn((f"Travel {name}", f"{wfo}/{x},{y}"), shared)
            name, wfo, x, y = travel[0]
            self.assertIn((f"Travel {name}", f"{wfo}/{x},{y}"), points["42.1234,-83.9876"])
            source.write_text("[]")
            with self.assertRaisesRegex(ValueError, "Missing Travel coordinates"):
                grids.bundled_grids(Path(root))

    def check_points(self, points, responses, expected_status):
        output = io.StringIO()
        with patch.object(grids, "urlopen", side_effect=responses) as fetch, \
                patch.object(grids.time, "sleep") as sleep, redirect_stdout(output):
            self.assertEqual(grids.validate(points), expected_status)
        self.assertEqual(fetch.call_count, len(responses))
        self.assertEqual(sleep.call_count, len(responses) - 1)
        return output.getvalue()

    def test_shared_coordinates(self):
        points = {"42.3000,-83.0000": [("Travel A", "DTX/1,2"), ("Regional B", "DTX/2,3")]}
        output = self.check_points(points, [response("DTX", 1, 2)], 1)
        self.assertIn("Regional B (42.3000,-83.0000): bundled DTX/2,3, NWS DTX/1,2", output)
        self.assertNotIn("Travel A", output)
        self.check_points({"42.3000,-83.0000": [("Travel A", "DTX/1,2")]}, [response("DTX", 1, 2)], 0)

    def test_failures(self):
        points = {str(i): [(f"Regional {i}", "DTX/1,2")] for i in range(3)}
        missing = HTTPError("url", 404, "Not Found", {}, None)
        output = self.check_points(points, [missing, response(None, None, None), response("DTX", 1, 2)], 1)
        self.assertIn("Failed Regional 0", output)
        self.assertIn("Failed Regional 1", output)
        self.assertIn("2 failed", output)
        for error in (TimeoutError(), HTTPError("url", 429, "Too Many Requests", {}, None),
                      HTTPError("url", 503, "Service Unavailable", {}, None)):
            with self.subTest(error=error):
                output = self.check_points(points, [error], 1)
                self.assertIn("2 coordinates unchecked", output)
