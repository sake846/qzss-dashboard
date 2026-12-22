const fs = require('node:fs');

const sourcePath = process.argv[2] || 'src/japan_s8.topojson';
const outputPath = process.argv[3] || 'src/JapanMapData.h';
const topology = JSON.parse(fs.readFileSync(sourcePath, 'utf8'));
const [scaleX, scaleY] = topology.transform.scale;
const [translateX, translateY] = topology.transform.translate;

const decodedArcs = topology.arcs.map((arc) => {
  let x = 0;
  let y = 0;
  return arc.map(([dx, dy]) => {
    x += dx;
    y += dy;
    return [x * scaleX + translateX, y * scaleY + translateY];
  });
});

const points = [];
const rings = [];
function addRing(references, prefecture) {
  const ring = [];
  for (let i = 0; i < references.length; i++) {
    const reference = references[i];
    const arc = reference >= 0 ? decodedArcs[reference] : [...decodedArcs[~reference]].reverse();
    ring.push(...(i ? arc.slice(1) : arc));
  }
  if (ring.length < 4 || points.length + ring.length > 65535) return;
  rings.push({ start: points.length, count: ring.length, prefecture });
  points.push(...ring);
}

for (const geometry of topology.objects.japan.geometries) {
  const prefecture = Number(geometry.properties.iso_3166_2.slice(-2));
  if (geometry.type === 'Polygon') {
    if (geometry.arcs.length) addRing(geometry.arcs[0], prefecture);
  } else if (geometry.type === 'MultiPolygon') {
    for (const polygon of geometry.arcs) {
      if (polygon.length) addRing(polygon[0], prefecture);
    }
  }
}

const pointRows = points.map(([lon, lat]) => `    {${lon.toFixed(5)}f, ${lat.toFixed(5)}f},`).join('\n');
const ringRows = rings.map(({ start, count, prefecture }) => `    {${start}, ${count}, ${prefecture}},`).join('\n');
const header = `#pragma once
#include <cstdint>

namespace JapanMapData {
struct Point { float lon; float lat; };
struct Ring { uint16_t start; uint16_t count; uint8_t prefecture; };
inline constexpr Point points[] = {
${pointRows}
};
inline constexpr Ring rings[] = {
${ringRows}
};
} // namespace JapanMapData
`;
fs.writeFileSync(outputPath, header);
process.stdout.write(`Wrote ${rings.length} rings and ${points.length} points to ${outputPath}\n`);
