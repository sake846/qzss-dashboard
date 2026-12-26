"""Build prefecture borders and designated-city wards from MLIT N03 (2025)."""
from io import BytesIO
from pathlib import Path
from urllib.request import urlretrieve
from zipfile import ZipFile
import sys

cache = Path(".pio")
sys.path.insert(0, str(cache / "gis_lib"))
import numpy as np
import shapefile
from shapely import LineString, MultiLineString, STRtree, difference, intersection, line_merge, union_all

STEM = "N03-20250101"
ARCHIVE_URL = "https://nlftp.mlit.go.jp/ksj/gml/data/N03/N03-2025/" + STEM + "_GML.zip"
ORIGIN = np.array([136000, 35000])


def source(archive, suffix):
    name = STEM + suffix
    return shapefile.Reader(shp=BytesIO(archive.read(name + ".shp")),
                            dbf=BytesIO(archive.read(name + ".dbf")))


def paths_of(geometry):
    if geometry.geom_type == "LineString" and not geometry.is_empty:
        yield geometry
    elif hasattr(geometry, "geoms"):
        for part in geometry.geoms:
            yield from paths_of(part)


def encode(line):
    rounded = np.rint(np.asarray(line.coords) * 1000).astype(int) - ORIGIN
    return rounded[np.r_[True, np.any(rounded[1:] != rounded[:-1], axis=1)]]


def prefecture_data(archive):
    rings = []
    owners = []
    with source(archive, "_prefecture") as reader:
        for sr in reader.iterShapeRecords(fields=["N03_007"]):
            code = sr.record[0]
            if not code or not code.isdigit():
                continue
            shape = sr.shape
            points = shape.points
            starts = list(shape.parts) + [len(points)]
            for a, b in zip(starts, starts[1:]):
                rings.append(LineString(points[a:b]))
                owners.append(int(code[:2]))
    tree = STRtree(rings)
    borders = {}
    shared_by_ring = {}
    for i, a in enumerate(rings):
        for j in tree.query(a):
            if owners[i] >= owners[j]:
                continue
            shared = list(paths_of(intersection(a, rings[j], grid_size=0.000001)))
            if shared:
                borders.setdefault((owners[i], owners[j]), []).extend(shared)
                shared_by_ring.setdefault(i, []).extend(shared)
                shared_by_ring.setdefault(j, []).extend(shared)
    for (first, second), shared in sorted(borders.items()):
        for line in paths_of(line_merge(MultiLineString(shared))):
            points = encode(line.simplify(0.0007, preserve_topology=False))
            if len(points) >= 2:
                yield first, second, points

    for i, ring in enumerate(rings):
        west, south, east, north = ring.bounds
        if max(east - west, north - south) < 0.003:
            continue
        shared = shared_by_ring.get(i)
        coast = difference(ring, union_all(shared), grid_size=0.000001) if shared else ring
        for line in paths_of(line_merge(coast)):
            points = encode(line.simplify(0.0007, preserve_topology=False))
            if len(points) >= 2:
                yield owners[i], 0, points


def ward_data(archive):
    with source(archive, "") as reader:
        for sr in reader.iterShapeRecords(fields=["N03_005", "N03_007"]):
            ward, code = sr.record
            if not ward or not code or not code.isdigit():
                continue
            shape = sr.shape
            points = shape.points
            starts = list(shape.parts) + [len(points)]
            for a, b in zip(starts, starts[1:]):
                line = LineString(points[a:b])
                west, south, east, north = line.bounds
                if max(east - west, north - south) < 0.001:
                    continue
                path = encode(line.simplify(0.0007))
                if len(path) >= 4:
                    yield int(code), path


def write_prefectures(archive):
    with Path("src/JmaPrefectureBoundaries.h").open("w", encoding="utf-8", newline="\n") as out:
        out.write("// Prefecture borders and coastline from MLIT N03. See tools/generate_admin_boundaries.py.\n"
                  "#pragma once\n#include <cstdint>\nnamespace JmaPrefectureBoundaries {\n"
                  "struct Point { int16_t x, y; };\n"
                  "struct Path { uint32_t start, count; int16_t minX, minY, maxX, maxY; uint8_t first, second; };\n"
                  "inline constexpr Point points[] = {\n")
        index = []
        position = 0
        for first, second, path in prefecture_data(archive):
            index.append((position, len(path), *path.min(axis=0), *path.max(axis=0), first, second))
            for x, y in path:
                out.write(f"{{{x},{y}}},\n")
            position += len(path)
        if not index:
            raise ValueError("No prefecture borders extracted")
        out.write("};\ninline constexpr Path paths[] = {\n")
        for item in index:
            out.write("{" + ",".join(map(str, item)) + "},\n")
        out.write("};\n}\n")
        print(f"{len(index)} prefecture and coast paths, {position} points", flush=True)


def write_wards(archive):
    wards = {}
    for code, path in ward_data(archive):
        wards.setdefault(code, []).append(path)
    with Path("src/AdministrativeWards.h").open("w", encoding="utf-8") as out:
        out.write("// Designated-city wards from MLIT N03. See tools/generate_admin_boundaries.py.\n"
                  "#pragma once\n#include \"JmaAreas.h\"\nnamespace AdministrativeWards {\n"
                  "inline constexpr int16_t paths[] = {\n")
        index = []
        position = 0
        for code, paths in sorted(wards.items()):
            start = position
            for path in paths:
                values = path.flatten()
                out.write(f"{len(path)}," + ",".join(map(str, values)) + ",\n")
                position += 1 + len(values)
            points = np.concatenate(paths)
            index.append((150000000 + code * 100, start, position, *points.min(axis=0), *points.max(axis=0)))
        out.write("};\ninline constexpr JmaAreas::Area areas[] = {\n")
        for item in index:
            out.write("{" + ",".join(map(str, item)) + "},\n")
        out.write("};\n}\n")
        print(f"{len(index)} wards, {position * 2} bytes", flush=True)


if __name__ == "__main__":
    cache.mkdir(exist_ok=True)
    path = cache / (STEM + "_GML.zip")
    if not path.exists():
        urlretrieve(ARCHIVE_URL, path)
    with ZipFile(path) as archive:
        write_wards(archive)
        write_prefectures(archive)
