"""Build the offline DCR overlay from JMA GIS archives (Python, pyshp, numpy, shapely)."""
from pathlib import Path
from io import BytesIO
from urllib.request import urlretrieve
from zipfile import ZipFile
import struct
import sys

cache = Path(".pio")
cache.mkdir(exist_ok=True)
sys.path.insert(0, str(cache / "gis_lib"))
import numpy as np
import shapefile
from shapely import LineString, snap, union_all

sources = {
    "20190125_AreaForecastLocalEEW": 1,
    "20190125_AreaForecastEEW": 1,
    "20240520_AreaTsunami": 5,
    "20241226_AreaInformationCity_volcano": 8,
    "20190125_AreaForecastLocalM_prefecture": 10,
    "20190125_AreaForecastLocalM_1saibun": 10,
    "20190125_AreaMarineAJ": 14,
}
areas = {}
prefecture_boundary_lines = {}
for name, hazard in sources.items():
    path = cache / (name + ".zip")
    if not path.exists():
        urlretrieve("https://www.data.jma.go.jp/developer/gis/" + name + "_GIS.zip", path)
    with ZipFile(path) as archive:
        dbf = next(n for n in archive.namelist() if n.endswith(".dbf"))
        dbf_data = archive.read(dbf)
        data = archive.read(dbf[:-3] + "shp")
        reader = shapefile.Reader(shp=BytesIO(data), dbf=BytesIO(dbf_data))
        records = reader.records()
    # Read multipart XY arrays directly to avoid millions of Python point objects.
    offset = 100
    eew = sorted(int(r[0]) for r in records) if hazard == 1 else []
    for record in records:
        start = offset + 8
        offset = start + 2 * struct.unpack_from(">I", data, offset + 4)[0]
        if not record[0].isdigit():
            continue
        code = int(record[0])
        if hazard == 8:
            prefecture = int(record[0][:2])
        if hazard == 1:
            code = eew.index(code) + (1 if code < 9900 else 57)
        if "1saibun" in name and code not in (130010,130020,130030,130040):
            continue
        if struct.unpack_from("<I", data, start)[0] not in (3,5):
            raise ValueError(name)
        parts, count = struct.unpack_from("<2I", data, start + 36)
        indices = np.frombuffer(data, "<i4", parts, start+44).tolist() + [count]
        xy = np.frombuffer(data, "<f8", count*2, start+44+parts*4).reshape(-1,2)
        paths = []
        tolerance = 0.001 if hazard == 8 else 0.012
        for a,b in zip(indices,indices[1:]):
            points = xy[a:b]
            if len(points)<2:
                continue
            size = max(np.ptp(points, axis=0))
            if size < tolerance and parts > 1:
                continue
            line = LineString(points).simplify(min(size/6,tolerance), preserve_topology=False)
            coords = np.rint(np.asarray(line.coords)*1000).astype(int)
            if len(coords)>=2:
                paths.append(coords)
        if not paths:
            paths = [np.rint(xy[:1]*1000).astype(int)]
        areas.setdefault((hazard,code),[]).extend(paths)
        if hazard == 8:
            prefecture_boundary_lines.setdefault(prefecture,[]).extend(
                LineString(path.astype(float)/1000.0) for path in paths
            )
    print(name, len(records), flush=True)

# Derive prefecture borders from the exact simplified, rounded municipality
# outlines stored above. Shared border segments therefore match pixel-for-pixel.
prefectures = sorted(prefecture_boundary_lines)
prefecture_edges = [union_all(prefecture_boundary_lines[prefecture]) for prefecture in prefectures]
prefecture_paths = []

def collect_prefecture_paths(geometry):
    if geometry.is_empty:
        return
    if geometry.geom_type in ("LineString", "LinearRing"):
        line = geometry.simplify(0.001, preserve_topology=False)
        if line.geom_type == "LineString" and len(line.coords) >= 2 and line.length > 0:
            prefecture_paths.append(line)
    elif hasattr(geometry, "geoms"):
        for part in geometry.geoms:
            collect_prefecture_paths(part)

for i, first in enumerate(prefecture_edges):
    first_bounds = first.bounds
    for second in prefecture_edges[i + 1:]:
        second_bounds = second.bounds
        if (first_bounds[0] > second_bounds[2] or second_bounds[0] > first_bounds[2] or
                first_bounds[1] > second_bounds[3] or second_bounds[1] > first_bounds[3]):
            continue
        # Neighboring municipality outlines can differ slightly after rounding.
        # Snap one prefecture's linework to the other's before intersecting so
        # short shared border pieces are retained instead of leaving visible gaps.
        collect_prefecture_paths(snap(first,second,0.003).intersection(second))

# Additional DCR codes that designate a union of several JMA areas.
for code, children in {
    12000:[12010,12020],14100:[14010,14020],15000:[15010,15020],
    16000:[16010,16020,16030],16100:[16010,16020],17000:[17010,17020],
    460000:[460040,460100]
}.items():
    areas[10,code]=[p for child in children for p in areas[10,child]]
for code, children in {
    191:[100,101,102],192:[110,111],281:[200,201,202],291:[201,210,220,250],
    292:[200,230,240],481:[310,311,312],482:[312,330],483:[340,341],
    484:[360,361],485:[390,391],486:[391,400],491:[300,310,311,312,330],
    492:[320,321],493:[340,341,350,360,361,370],494:[380,390,391,400],
    681:[520,521,522],682:[550,551],683:[600,601],691:[522,530,580,610],
    692:[500,520,540,550,551],693:[510,521,560,570,590,601,701,710,750],
    781:[700,701],782:[710,711,712],783:[712,720],784:[712,730,731],
    785:[712,740],786:[750,751],787:[770,771,772,773],
    791:[750,751,760,770],792:[711,712,720,730,731,740,773],
    793:[771,772],891:[800,801,802]
}.items():
    if (5,code) not in areas:
        areas[5,code]=[p for child in children for p in areas[5,child]]

with open("src/JmaAreas.h","w",encoding="utf8") as out:
    out.write("""// Simplified from Japan Meteorological Agency GIS data. See README.md and tools/generate_areas.py.
#pragma once
#include <cstdint>
namespace JmaAreas {
struct Area { uint32_t key, start, end; int16_t minX, minY, maxX, maxY; };
inline constexpr int16_t paths[] = {
""")
    index = []
    pos = 0
    for (hazard,code), paths in sorted(areas.items()):
        start = pos
        for path in paths:
            values = (path-[136000,35000]).flatten()
            assert len(path)<32768 and abs(values).max()<32768
            out.write(str(len(path))+","+",".join(map(str,values)) + ",\n")
            pos += 1 + len(values)
        bounds = np.concatenate(paths, axis=0) - np.array([136000,35000])
        index.append((hazard*10000000+code,start,pos,
                      int(bounds[:,0].min()),int(bounds[:,1].min()),
                      int(bounds[:,0].max()),int(bounds[:,1].max())))
    out.write("};\ninline constexpr Area areas[] = {\n")
    for row in index:
        out.write("{%d,%d,%d,%d,%d,%d,%d},\n"%row)
    out.write("};\n}\n")

with open("src/JmaPrefectureBoundaries.h", "w", encoding="utf8") as out:
    out.write("""// Shared prefecture borders derived from JMA municipality polygons.
#pragma once
#include <cstdint>
namespace JmaPrefectureBoundaries {
struct Point { int16_t x, y; };
struct Path { uint32_t start, count; int16_t minX, minY, maxX, maxY; };
inline constexpr Point points[] = {
""")
    paths = []
    points = []
    for line in prefecture_paths:
        coordinates = np.rint(np.asarray(line.coords) * 1000).astype(int)
        coordinates -= np.array([136000, 35000])
        if len(coordinates) < 2:
            continue
        start = len(points)
        points.extend((int(x), int(y)) for x, y in coordinates)
        minimum = coordinates.min(axis=0)
        maximum = coordinates.max(axis=0)
        paths.append((start,len(coordinates),int(minimum[0]),int(minimum[1]),
                      int(maximum[0]),int(maximum[1])))
    for x, y in points:
        out.write("{%d,%d},\n" % (x, y))
    out.write("};\ninline constexpr Path paths[] = {\n")
    for start,count,min_x,min_y,max_x,max_y in paths:
        out.write("{%d,%d,%d,%d,%d,%d},\n" % (start,count,min_x,min_y,max_x,max_y))
    out.write("};\n}\n")
print(len(paths), "prefecture border paths,", len(points), "points")
print(len(index), "areas,",pos*2,"bytes of paths")
