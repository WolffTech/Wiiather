import ast
import json
import re
import sys
import time
from collections import defaultdict
from http.client import HTTPException
from pathlib import Path
from urllib.error import HTTPError
from urllib.request import Request, urlopen

GEN = Path(__file__).resolve().parent.parent / "source" / "gen"
USER_AGENT = "Wiiather grid validator (https://github.com/WolffTech/Wiiather; nick@wolff.tech)"


def bundled_rows(kind):
    base = GEN / f"{kind}_cities_gen"
    count = re.search(rf"#define {kind.upper()}_CITY_COUNT (\d+)", base.with_suffix(".h").read_text())
    rows = []
    for line in base.with_suffix(".c").read_text().splitlines():
        line = line.strip()
        if line.startswith("{") and line.endswith("},"):
            rows.append(ast.literal_eval(line[1:-2]))
    if not count or not rows or len(rows) != int(count[1]):
        raise ValueError(f"Could not read all bundled {kind} cities")
    return rows


def grid(wfo, x, y):
    if (not isinstance(wfo, str) or not re.fullmatch("[A-Z]{3}", wfo)
            or type(x) is not int or type(y) is not int):
        raise ValueError(f"Invalid grid ({wfo}, {x}, {y})")
    return f"{wfo}/{x},{y}"


def bundled_grids(ws4kp):
    source = ws4kp / "datagenerators" / "output" / "travelcities.json"
    travel = {city["Name"]: city for city in json.loads(source.read_text())}
    points = defaultdict(list)

    def add(label, lat, lon, wfo, x, y):
        if not (-90 <= lat <= 90 and -180 <= lon <= 180):
            raise ValueError(f"Invalid coordinates for {label}")
        points[f"{lat:.4f},{lon:.4f}"].append((label, grid(wfo, x, y)))

    for name, wfo, x, y in bundled_rows("travel"):
        if name not in travel:
            raise ValueError(f"Missing Travel coordinates for {name} in {source}")
        city = travel[name]
        add(f"Travel {name}", float(city["Latitude"]), float(city["Longitude"]), wfo, x, y)
    for name, lat, lon, wfo, x, y in bundled_rows("regional"):
        add(f"Regional {name}", lat, lon, wfo, x, y)
    return points


def fetch_grid(point):
    request = Request(f"https://api.weather.gov/points/{point}",
                      headers={"User-Agent": USER_AGENT, "Accept": "application/geo+json"})
    with urlopen(request, timeout=20) as response:
        props = json.load(response)["properties"]
    return grid(props["gridId"], props["gridX"], props["gridY"])


def validate(points):
    mismatches = failures = 0
    total = sum(map(len, points.values()))
    print(f"Checking {total} cities at {len(points)} distinct coordinates", flush=True)
    for i, (point, cities) in enumerate(points.items()):
        if i:
            time.sleep(1)
        try:
            actual = fetch_grid(point)
        except (OSError, HTTPException, ValueError, KeyError, TypeError) as error:
            failures += len(cities)
            names = ", ".join(label for label, _ in cities)
            print(f"Failed {names} ({point}): {error}", flush=True)
            if isinstance(error, HTTPError):
                error.close()
                if error.code != 429 and error.code < 500:
                    continue
            if isinstance(error, (OSError, HTTPException)):
                print(f"Stopping with {len(points) - i - 1} coordinates unchecked.")
                return 1
            continue
        for label, expected in cities:
            if expected != actual:
                mismatches += 1
                print(f"{label} ({point}): bundled {expected}, NWS {actual}", flush=True)
    print(f"{total} cities, {mismatches} mismatches, {failures} failed")
    return 1 if mismatches or failures else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Expected the path to a ws4kp checkout")
    try:
        points = bundled_grids(Path(sys.argv[1]))
    except (OSError, KeyError, SyntaxError, TypeError, ValueError) as error:
        sys.exit(f"Cannot load grid data: {error}")
    sys.exit(validate(points))
