"""Build offline surrounding coastline data from Natural Earth 50m land GeoJSON."""
from pathlib import Path
import json
import re
import sys
from urllib.request import urlretrieve

cache = Path(".pio")
cache.mkdir(exist_ok=True)
sys.path.insert(0, str(cache / "gis_lib"))
from shapely.geometry import Polygon, box, shape
from shapely.ops import unary_union

SOURCE_URL = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/ne_50m_land.geojson"
SOURCE_PATH = cache / "ne_50m_land.geojson"
JAPAN_HEADER = Path("src/JapanMapData.h")
OUTPUT_PATH = Path("src/SurroundingMapData.h")

if not SOURCE_PATH.exists():
    urlretrieve(SOURCE_URL, SOURCE_PATH)

# Load existing Japan prefecture polygons to avoid drawing duplicate coastlines.
jp_text = JAPAN_HEADER.read_text(encoding="utf-8")
jp_pts = [(float(lon), float(lat)) for lon, lat in re.findall(r"\{([\d.-]+)f,\s*([\d.-]+)f\}", jp_text)]
jp_rings = [(int(s), int(c), int(p)) for s, c, p in re.findall(r"\{(\d+),\s*(\d+),\s*(\d+)\}", jp_text)]
jp_polys = []
for s, c, _ in jp_rings:
    coords = jp_pts[s : s + c]
    if len(coords) >= 4:
        if coords[0] != coords[-1]:
            coords.append(coords[0])
        poly = Polygon(coords).buffer(0)
        if not poly.is_empty:
            jp_polys.append(poly)
jp_union = unary_union(jp_polys)

# Clip to the East Asia / western Pacific area around Japan (Korea through Ogasawara).
bbox = box(116.0, 20.0, 155.0, 52.0)
data = json.loads(SOURCE_PATH.read_text(encoding="utf-8"))

points = []
rings = []
for feature in data["features"]:
    geom = shape(feature["geometry"]).buffer(0)
    inter = geom.intersection(bbox)
    if inter.is_empty:
        continue
    polys = [inter] if inter.geom_type == "Polygon" else [g for g in inter.geoms if g.geom_type == "Polygon"]
    for poly in polys:
        if poly.area <= 0:
            continue
        overlap = poly.intersection(jp_union).area / poly.area
        if overlap > 0.5:
            continue
        simplified = poly.simplify(0.05, preserve_topology=True)
        if simplified.is_empty or simplified.geom_type != "Polygon":
            continue
        # Clipping closes land polygons along the box. Only export coastline
        # segments, keeping each open path separate so the renderer won't join them.
        coast = simplified.exterior
        if coast.intersects(bbox.boundary):
            coast = coast.difference(bbox.boundary)
        for path in getattr(coast, "geoms", [coast]):
            coords = list(path.coords)
            if len(coords) < 2:
                continue
            if len(points) + len(coords) > 65535:
                raise RuntimeError("Too many points for uint16_t index")
            rings.append((len(points), len(coords)))
            points.extend(coords)

point_rows = "\n".join(f"    {{{lon:.5f}f, {lat:.5f}f}}," for lon, lat in points)
ring_rows = "\n".join(f"    {{{start}, {count}}}," for start, count in rings)
header = f"""#pragma once
#include <cstdint>

namespace SurroundingMapData {{
struct Point {{ float lon; float lat; }};
struct Ring {{ uint16_t start; uint16_t count; }};
inline constexpr Point points[] = {{
{point_rows}
}};
inline constexpr Ring rings[] = {{
{ring_rows}
}};
}} // namespace SurroundingMapData
"""
OUTPUT_PATH.write_text(header, encoding="utf-8")
print(f"Wrote {len(rings)} rings and {len(points)} points to {OUTPUT_PATH}")
