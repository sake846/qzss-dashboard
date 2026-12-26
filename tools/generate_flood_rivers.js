const fs = require('node:fs');
const path = require('node:path');

const tablePath = process.argv[2] || 'src/QzssDcrCodeTables.h';
const sourceDir = process.argv[3] || '.pio/river-source/geojson';
const outputPath = process.argv[4] || 'src/FloodRiverData.h';
const tolerance = 0.0004;
const table = fs.readFileSync(tablePath, 'utf8');
const tableStart = table.indexOf('static constexpr Entry kFloodForecastRegion[] = {');
const tableEnd = table.indexOf('static constexpr Entry kFloodWarningLevel[] = {', tableStart);
if (tableStart < 0 || tableEnd < 0) throw new Error('Could not find the flood-region code table.');

const riverCodes = new Set();
for (const match of table.slice(tableStart, tableEnd).matchAll(/\{(\d+)ULL,/g)) {
    const region = match[1].padStart(12, '0');
    const river = region.slice(0, 10);
    if (river.slice(6) !== '9999') riverCodes.add(river);
}

function pointDistanceSquared(point, a, b) {
    const latitudeScale = Math.cos((a[1] + b[1] + point[1]) * Math.PI / 540);
    const px = point[0] * latitudeScale;
    const ax = a[0] * latitudeScale;
    const bx = b[0] * latitudeScale;
    const dx = bx - ax;
    const dy = b[1] - a[1];
    if (dx === 0 && dy === 0) {
        const ex = px - ax;
        const ey = point[1] - a[1];
        return ex * ex + ey * ey;
    }
    const t = Math.max(0, Math.min(1, ((px - ax) * dx + (point[1] - a[1]) * dy) /
        (dx * dx + dy * dy)));
    const ex = px - (ax + t * dx);
    const ey = point[1] - (a[1] + t * dy);
    return ex * ex + ey * ey;
}

function simplify(points) {
    const quantized = [];
    for (const [longitude, latitude] of points) {
        const point = [Math.round(longitude * 10000) / 10000, Math.round(latitude * 10000) / 10000];
        if (!quantized.length || point[0] !== quantized.at(-1)[0] || point[1] !== quantized.at(-1)[1])
            quantized.push(point);
    }
    if (quantized.length < 3) return quantized;
    const keep = new Uint8Array(quantized.length);
    keep[0] = keep[quantized.length - 1] = 1;
    const stack = [[0, quantized.length - 1]];
    const toleranceSquared = tolerance * tolerance;
    while (stack.length) {
        const [first, last] = stack.pop();
        let best = toleranceSquared;
        let bestIndex = -1;
        for (let i = first + 1; i < last; ++i) {
            const distance = pointDistanceSquared(quantized[i], quantized[first], quantized[last]);
            if (distance > best) {
                best = distance;
                bestIndex = i;
            }
        }
        if (bestIndex >= 0) {
            keep[bestIndex] = 1;
            stack.push([first, bestIndex], [bestIndex, last]);
        }
    }
    return quantized.filter((_, index) => keep[index]);
}

async function loadRiver(river) {
    const file = path.join(sourceDir, `${river}.json`);
    if (fs.existsSync(file)) return JSON.parse(fs.readFileSync(file, 'utf8'));
    const url = `https://geoshape.ex.nii.ac.jp/river/resource/${river.slice(0, 6)}/${river}/stream.json`;
    const response = await fetch(url);
    if (response.status === 404) return null;
    if (!response.ok) throw new Error(`Could not download ${river}: HTTP ${response.status}`);
    fs.mkdirSync(sourceDir, { recursive: true });
    const body = Buffer.from(await response.arrayBuffer());
    fs.writeFileSync(file, body);
    return JSON.parse(body.toString('utf8'));
}

async function main() {
    const points = [];
    const paths = [];
    let missing = 0;
    for (const river of [...riverCodes].sort()) {
        const collection = await loadRiver(river);
        if (!collection) {
            ++missing;
            continue;
        }
        for (const feature of collection.features || []) {
            if (String(feature.properties?.W05_002 || '').padStart(10, '0') !== river) continue;
            const geometry = feature.geometry;
            const lines = geometry?.type === 'LineString' ? [geometry.coordinates] :
                geometry?.type === 'MultiLineString' ? geometry.coordinates : [];
            for (const line of lines) {
                const coordinates = simplify(line);
                if (coordinates.length < 2 || coordinates.length > 65535) continue;
                const start = points.length;
                let previousLongitude = Math.round(coordinates[0][0] * 10000);
                let previousLatitude = Math.round(coordinates[0][1] * 10000);
                for (let i = 1; i < coordinates.length; ++i) {
                    const longitude = Math.round(coordinates[i][0] * 10000);
                    const latitude = Math.round(coordinates[i][1] * 10000);
                    const dx = longitude - previousLongitude;
                    const dy = latitude - previousLatitude;
                    if (dx < -32768 || dx > 32767 || dy < -32768 || dy > 32767)
                        throw new Error(`River ${river} contains a coordinate jump too large to encode.`);
                    points.push({ dx, dy });
                    previousLongitude = longitude;
                    previousLatitude = latitude;
                }
                paths.push({ river: Number(river), start, count: coordinates.length,
                    lon: Math.round(coordinates[0][0] * 10000), lat: Math.round(coordinates[0][1] * 10000) });
            }
        }
    }
    const pointRows = points.map(({ dx, dy }) => `    {${dx},${dy}},`).join('\n');
    const pathRows = paths.map(({ river, start, count, lon, lat }) =>
        `    {${river}ULL,${start},${count},${lon},${lat}},`).join('\n');
    const header = `// Generated by tools/generate_flood_rivers.js from the NII Geoshape / MLIT W05 river centerlines.
#pragma once
#include <cstdint>

namespace FloodRiverData {
struct Delta { int16_t longitude; int16_t latitude; };
struct Path { uint64_t riverCode; uint32_t start; uint16_t count; int32_t longitude; int32_t latitude; };
inline constexpr Delta deltas[] = {
${pointRows}
};
inline constexpr Path paths[] = {
${pathRows}
};
} // namespace FloodRiverData
`;
    fs.writeFileSync(outputPath, header);
    console.log(`Wrote ${paths.length} river sections and ${points.length} delta points; ${missing} river codes had no source geometry.`);
}

main().catch(error => {
    console.error(error.message);
    process.exitCode = 1;
});
