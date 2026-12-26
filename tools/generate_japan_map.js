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
const arcUses = new Map();
function collectArcReferences(value, geometryIndex) {
  if (Array.isArray(value)) {
    for (const item of value) collectArcReferences(item, geometryIndex);
  } else if (Number.isInteger(value)) {
    const arcIndex = value >= 0 ? value : ~value;
    let use = arcUses.get(arcIndex);
    if (!use) {
      use = { geometries: new Set(), reference: value };
      arcUses.set(arcIndex, use);
    }
    use.geometries.add(geometryIndex);
  }
}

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

for (let geometryIndex = 0; geometryIndex < topology.objects.japan.geometries.length; geometryIndex++) {
  const geometry = topology.objects.japan.geometries[geometryIndex];
  collectArcReferences(geometry.arcs, geometryIndex);
  const prefecture = Number(geometry.properties.iso_3166_2.slice(-2));
  if (geometry.type === 'Polygon') {
    if (geometry.arcs.length) addRing(geometry.arcs[0], prefecture);
  } else if (geometry.type === 'MultiPolygon') {
    for (const polygon of geometry.arcs) {
      if (polygon.length) addRing(polygon[0], prefecture);
    }
  }
}

const coastlinePoints = [];
const coastlineArcs = [];
for (const [arcIndex, use] of arcUses) {
  if (use.geometries.size !== 1) continue;
  const reference = use.reference;
  const arc = reference >= 0 ? decodedArcs[arcIndex] : [...decodedArcs[arcIndex]].reverse();
  if (arc.length < 2 || coastlinePoints.length + arc.length > 65535) continue;
  coastlineArcs.push({ start: coastlinePoints.length, count: arc.length });
  coastlinePoints.push(...arc);
}

const pointRows = points.map(([lon, lat]) => `    {${lon.toFixed(5)}f, ${lat.toFixed(5)}f},`).join('\n');
const ringRows = rings.map(({ start, count, prefecture }) => `    {${start}, ${count}, ${prefecture}},`).join('\n');
const coastlinePointRows = coastlinePoints.map(([lon, lat]) => `    {${lon.toFixed(5)}f, ${lat.toFixed(5)}f},`).join('\n');
const coastlineArcRows = coastlineArcs.map(({ start, count }) => `    {${start}, ${count}},`).join('\n');
const header = `#pragma once
#include <cstdint>

namespace JapanMapData {
struct Point { float lon; float lat; };
struct Ring { uint16_t start; uint16_t count; uint8_t prefecture; };
struct CoastlineArc { uint16_t start; uint16_t count; };
inline constexpr Point points[] = {
${pointRows}
};
inline constexpr Ring rings[] = {
${ringRows}
};
inline constexpr Point coastlinePoints[] = {
${coastlinePointRows}
};
inline constexpr CoastlineArc coastlineArcs[] = {
${coastlineArcRows}
};
} // namespace JapanMapData
`;
fs.writeFileSync(outputPath, header);
process.stdout.write(`Wrote ${rings.length} rings, ${points.length} map points, and ${coastlineArcs.length} coastline arcs (${coastlinePoints.length} points) to ${outputPath}\n`);
