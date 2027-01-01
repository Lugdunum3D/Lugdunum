// Node-only validation at report generation time. Never follow paths from a manifest.
import {isDeepStrictEqual} from 'node:util';
import {crc32} from 'node:zlib';
import {captureLayout, nativePlaneNames, planeSizes, unpack} from './pixels.mjs';
import {centerExtent, chartRow, chartSide, edgeExtent} from './chart-layout.mjs';
import {chartInputs, exposureModel, simulate, standardCurve} from './exposure.mjs';

const codes = chartInputs.map(rgb => rgb.map(c => 255 * Math.min(c, 1)));

// Binary16 storage may round either way. Exact inputs, including zero and
// powers of two, must be preserved. Only finite decoded chart values enter here.
function matchesHalf(stored, input) {
    if (stored === input) return true;
    const step = 2 ** Math.max(-24, Math.floor(Math.log2(input)) - 10);
    return stored === Math.floor(input / step) * step || stored === Math.ceil(input / step) * step;
}

function matchesHdr(m, data, i, rgb, boundary) {
    if (!boundary) {
        return matchesHalf(data[i],rgb[0]) && matchesHalf(data[i+1],rgb[1]) && matchesHalf(data[i+2],rgb[2]);
    }
    // Both neighbors are interior pixels. Use the actual rounded inputs for
    // the resolve, with a single coverage count shared by all three channels.
    const counts = m.samples === 1 ? [0,4] : m.standardSampleLocations ? [2] : [0,1,2,3,4];
    return counts.some(n => rgb.every((_,c) => matchesHalf(data[i+c],
        (n * data[i+c-3] + (4-n) * data[i+c+3]) / 4)));
}

// All exports in one report must describe the same GPU, driver and curve.
export function checkCaptureSource(m, key, first) {
    const ids = ['vendorId','deviceId','driverVersion'];
    if (!ids.every(k => Number.isInteger(m.gpu?.[k]) && m.gpu[k] >= 0 && m.gpu[k] <= 0xffffffff) ||
        !isDeepStrictEqual(m.toneMapping, standardCurve)) {
        throw Error('Invalid GPU or tone mapping metadata for ' + key);
    }
    if (first && !isDeepStrictEqual(m.gpu, first.gpu)) throw Error('Inconsistent GPU or driver for ' + key);
}

function matches(data, i, rgb) {
    return Math.abs(data[i] - rgb[0]) <= 0.5 && Math.abs(data[i+1] - rgb[1]) <= 0.5 &&
           Math.abs(data[i+2] - rgb[2]) <= 0.5;
}

// Both heights are multiples of four. Only the 962-wide chart has pixels
// centered on a boundary, at x=240 and x=721. Resolve stored colors, not SDR.
function checkBoundary(m, data, i, left, right) {
    if (m.samples === 1) return matches(data, i, left) || matches(data, i, right);
    for (let c = 0; c < 3; c++) {
        const a = Math.round(left[c]), b = Math.round(right[c]), v = data[i+c];
        if (m.standardSampleLocations) {
            // Half steps can round either way both at storage and at resolve.
            const slack = (Number.isInteger(left[c]) && Number.isInteger(right[c])) ? 0.5 : 1;
            if (Math.abs(v - (a + b) / 2) > slack) return false;
        } else if (v < Math.min(a,b) - 1 || v > Math.max(a,b) + 1) return false;
    }
    // Even at unknown coverage, green and blue must remain complementary.
    if (left === codes[12] && Math.abs(data[i+1] + data[i+2] - 255) > 1) return false;
    return true;
}

function validatePixels(m, bytes) {
    const {before, background, after} = unpack(m, bytes);
    const expected = simulate({before, background}, exposureModel(0, m.toneMapping));
    const {width, height} = m;
    let maxError = 0, exact = 0;
    for (let y = 0; y < height; y++) {
        const row = chartSide * chartRow(y, height);
        for (let x = 0; x < width; x++) {
            const p = y * width + x, i = 3 * p;
            const u = (x + 0.5) * chartSide;
            const patch = row + Math.floor(u / width);
            const boundary = u % width === 0;
            const valid = before instanceof Float32Array ? matchesHdr(m, before, i, chartInputs[patch], boundary)
                : boundary ? checkBoundary(m, before, i, codes[patch-1], codes[patch]) : matches(before, i, codes[patch]);
            if (!valid) throw Error(m.key + ' unexpected scene color at ' + x + ',' + y);
            const error = Math.max(Math.abs(expected[i] - after[i]), Math.abs(expected[i+1] - after[i+1]),
                                   Math.abs(expected[i+2] - after[i+2]));
            if (error > 1) throw Error(m.key + ' tone mapping mismatch at ' + x + ',' + y);
            if (!error) exact++;
            maxError = Math.max(maxError, error);
        }
    }
    return {exact, maxError};
}

function readChart(read, samples, {width,height}, first) {
    const key = 'chart-' + samples + 'x-' + width + 'x' + height;
    const m = JSON.parse(read(key + '.json').toString('utf8'));
    if (m.scene !== 'emissive-chart' || m.width !== width || m.height !== height || !captureLayout(m).full ||
        m.samples !== samples || m.bloom !== false || m.origin !== 'top-left' || m.packed !== true ||
        typeof m.standardSampleLocations !== 'boolean' || !Number.isSafeInteger(m.frame) || m.frame < 1 ||
        !isDeepStrictEqual(m.inputs, chartInputs) ||
        !m.planes || Object.keys(m.planes).length !== 3) {
        throw Error('Incompatible chart metadata for ' + key);
    }
    checkCaptureSource(m,key,first);
    const sizes = planeSizes(m);
    const bytes = Buffer.concat(nativePlaneNames.map((name,index) => {
        const file = key + '.' + name + '.raw', info = m.planes[name];
        if (info.file !== file) {
            throw Error('Invalid plane description for ' + file);
        }
        const raw = read(file);
        if (raw.length !== sizes[index] || crc32(raw) !== info.crc32) throw Error('Damaged plane ' + file);
        // A covered patch writes transparent black. Check alpha too, even on the black patch.
        if (name === 'background' && raw.some(v => v !== 0)) throw Error('Unexpected background in ' + file);
        return raw;
    }));
    if (m.planes.background.vkFormat !== m.planes.after.vkFormat) {
        throw Error('Destination format changed within ' + key);
    }
    const entry = {...m, key};
    return {entry, bytes, stats:validatePixels(entry, bytes)};
}

export function loadCharts(read) {
    const charts = [];
    for (const samples of [1, 4]) {
        const full = readChart(read, samples, centerExtent, charts[0]?.entry);
        const edge = readChart(read, samples, edgeExtent, full.entry);
        if (edge.entry.frame <= full.entry.frame) throw Error('Unexpected chart frame order');
        charts.push(full, edge);
    }
    const first = charts[0].entry;
    for (const {entry} of charts) {
        if (entry.standardSampleLocations !== first.standardSampleLocations ||
            nativePlaneNames.some(k => entry.planes[k].vkFormat !== first.planes[k].vkFormat)) {
            throw Error('Inconsistent chart set at ' + entry.key);
        }
    }
    return charts;
}
