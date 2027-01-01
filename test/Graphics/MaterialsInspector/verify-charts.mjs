// node verify-charts.mjs <emissive exports> <report.html>
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {crc32, gunzipSync} from 'node:zlib';
import {checkCaptureSource, loadCharts} from './chart-import.mjs';
import {decodePayload} from './pixels.mjs';
import {chartAt, chartPreview, chartResponse, channelAt, exposureModel} from './exposure.mjs';
import {centerExtent, chartComparison, chartIndex, edgeExtent} from './chart-layout.mjs';
import {chartAnalysis} from './chart-analysis.mjs';
import {checkResolveModels, verifyResolve} from './verify-resolve.mjs';

function checkAnalysis(patches) {
    for (const plane of ['before','after']) {
        for (const channel of ['max',0,1,2]) {
            const a = chartAnalysis(patches,channel,plane);
            const read = v => channel === 'max' ? Math.max(...v) : v[channel];
            const mismatch = [];
            let peak = 0;
            for (const name of ['legacy','vulkan','ideal']) {
                const bins = a.bins[name];
                // Every center occurs once, in the right interval on a common scale.
                assert.deepEqual([...bins.values()].flat().sort((x,y) => x-y), patches.map((_,i) => i));
                for (const [bin,ids] of bins) {
                    peak = Math.max(peak,ids.length);
                    assert.ok(bin >= 0 && bin < 64);
                    for (const id of ids) {
                        const value = read(patches[id][name][plane]);
                        const unit = plane === 'before' ? 0.125 : 4;
                        assert.ok(value >= bin*unit && (value < (bin+1)*unit || (value === 8 && bin === 63)));
                        assert.equal(a.rows[id][name].bucket,bin);
                    }
                }
            }
            assert.equal(a.peak,peak);
            for (const [i,p] of patches.entries()) {
                const row = a.rows[i], input = read(p.input);
                for (const name of ['legacy','ideal']) {
                    const expected = channelAt(input,exposureModel(0),name === 'legacy');
                    for (const step of Object.keys(expected)) assert.equal(row[name][step],expected[step]);
                }
                const stored = read(p.vulkan.before), code = read(p.vulkan.after);
                assert.equal(row.vulkan.input,input);
                assert.equal(row.vulkan.stored,stored);
                assert.equal(row.vulkan.sdr,code);
                for (const step of ['exposed','mapped','encoded']) assert.equal(row.vulkan[step],null);
                if (stored !== read(p.legacy.before) || code !== read(p.legacy.after)) mismatch.push(i);
            }
            assert.deepEqual(a.losses.mismatch,mismatch);
            if (channel === 'max') {
                assert.deepEqual(a.losses.quantized,[1,2,3]);
                assert.deepEqual(a.losses.clipped,[5,6,7,8,9,10,14,15]);
                assert.deepEqual(a.losses.white,[9,10,14,15]);
                assert.equal(a.bins.legacy.get(plane === 'before' ? 8 : 56).length,12);
            }
        }
    }
    const copy = structuredClone(patches);
    copy[0].vulkan.before[1] = 1/255;
    copy[1].vulkan.after[2] = 2;
    const check = (ch,i,field,difference) => {
        const a = chartAnalysis(copy,ch,'after');
        assert.ok(a.losses.mismatch.includes(i));
        assert.equal(a.rows[i][field],difference);
    };
    check(1,0,'storageError',1/255);
    check(2,1,'outputError',2);
    assert.ok(!chartAnalysis(copy,0,'before').losses.mismatch.includes(0));
}

checkResolveModels();
const response = chartResponse();
assert.equal(response.length,2049);
for (const [i,point] of response.entries()) {
    assert.equal(point.input,i/256);
    for (const key of ['legacy','ideal']) {
        assert.ok(Number.isInteger(point[key]) && point[key] >= 0 && point[key] <= 255);
        if (i) assert.ok(point[key] >= response[i-1][key]);
    }
    if (point.input >= 1) assert.equal(point.legacy,224);
}
for (const [level,legacy,ideal] of [[0,0,0],[0.5,191,191],[1,224,224],[2,224,249],[4,224,255],[8,224,255]]) {
    assert.deepEqual(response[level*256],{input:level,legacy,ideal});
}
console.log('Verified 2049 response samples, UNORM8 plateau and HDR checkpoints.');

const [, , directory, report] = process.argv;
if (!directory || !report) throw Error('Usage: node verify-charts.mjs <charts> <report.html>');
const read = file => readFileSync(join(directory, file));
const html = readFileSync(report, 'utf8');
function block(id) {
    const tag = 'id="' + id + '">';
    const index = html.indexOf(tag);
    assert.ok(index >= 0 && html.indexOf(tag, index + 1) === -1, 'Missing or duplicate ' + id);
    const start = index + tag.length;
    return html.slice(start, html.indexOf('</script>', start));
}

const materials = JSON.parse(block('manifest'));
assert.equal(materials.length, 18);
const entries = JSON.parse(block('chart-manifest'));
for (const m of materials) assert.deepEqual(m.gpu,entries[0].gpu);
const first = materials[0];
const other = {...first.gpu,driverVersion:(first.gpu.driverVersion ^ 1) >>> 0};
assert.throws(() => checkCaptureSource({...first,gpu:other},first.key,entries[0]), /Inconsistent GPU/);
assert.throws(() => checkCaptureSource({...first,gpu:null},first.key), /metadata/);
assert.throws(() => checkCaptureSource({...first,toneMapping:null},first.key), /metadata/);
const keys = ['chart-1x-1280x720','chart-1x-962x540','chart-4x-1280x720','chart-4x-962x540'];
assert.deepEqual(entries.map(m => m.key), keys);
assert.equal(chartIndex(entries,centerExtent,1),0);
assert.equal(chartIndex(entries,edgeExtent,1),1);
assert.equal(chartIndex(entries,centerExtent,4),2);
assert.equal(chartIndex(entries,edgeExtent,4),3);
assert.equal(chartIndex(entries,edgeExtent,2),-1);
const charts = loadCharts(read);
let pixels = 0;
for (const [index, m] of entries.entries()) {
    const {key, ...metadata} = m;
    assert.deepEqual(metadata, JSON.parse(read(key + '.json')));
    const encoded = block('chart-data-' + index);
    const native = gunzipSync(Buffer.from(encoded, 'base64'));
    const planes = await decodePayload(m, encoded);
    // Verify raw alpha and byte order independently of the page decoder.
    const count = m.width * m.height;
    const hdr = m.planes.before.vkFormat === 97;
    assert.equal(native.length, (hdr ? 16 : 12) * count);
    let offset = 0;
    for (const name of ['before', 'background', 'after']) {
        const file = read(key + '.' + name + '.raw');
        assert.ok(native.subarray(offset, offset + file.length).equals(file), key + ' ' + name);
        offset += file.length;
        const rgb = planes[name], r = m.planes[name].vkFormat === 44 ? 2 : 0;
        assert.equal(rgb.length, count * 3);
        if (name === 'before' && hdr) {
            // Decode independently of pixels.mjs, including alpha on the fully covered chart.
            const view = new DataView(file.buffer,file.byteOffset,file.byteLength);
            for (let p = 0; p < count; p++) {
                if (view.getFloat16(8*p+6,true) !== 1) throw Error('Invalid scene alpha at '+p);
                for (let c=0;c<3;c++) {
                    if (view.getFloat16(8*p+2*c,true) !== rgb[3*p+c]) throw Error('FP16 mismatch at '+p);
                }
            }
            continue;
        }
        for (let p = 0; p < count; p++) {
            if (rgb[3*p] !== file[4*p+r] || rgb[3*p+1] !== file[4*p+1] || rgb[3*p+2] !== file[4*p+2-r]) {
                throw Error('RGB mismatch in ' + key + ' ' + name + ' at pixel ' + p);
            }
        }
    }
    if (m.width === 962) {
        console.log(key, 'resolve checks', verifyResolve({m,planes}));
        if (m.samples === 4 && m.standardSampleLocations) {
            const fallback = verifyResolve({m:{...m,standardSampleLocations:false},planes});
            assert.equal(fallback.compared,0);
        }
    }
    if (m.width === 1280) {
        const predictions = chartAt(exposureModel(0, m.toneMapping));
        const patches = chartComparison({m, planes}, predictions);
        assert.equal(patches.length, 16);
        checkAnalysis(patches);
        console.log(key, 'verified three histograms over both stages, four channels, loss diagnostics and GPU gaps.');
        for (const [i, p] of patches.entries()) {
            const x = 160 + 320 * (i % 4), y = 90 + 180 * Math.floor(i / 4);
            assert.deepEqual([p.x, p.y, p.input], [x, y, m.inputs[i]]);
            for (const name of ['before', 'after']) {
                const pixel = y * m.width + x;
                if (hdr && name === 'before') {
                    const view = new DataView(native.buffer,native.byteOffset + 8*pixel,8);
                    assert.deepEqual(p.vulkan.before,[0,2,4].map(offset => view.getFloat16(offset,true)));
                } else {
                    const start = 4 * pixel + (name === 'before' ? 0 : (hdr ? 12 : 8) * count);
                    const raw = Array.from(native.subarray(start, start + 3));
                    if (m.planes[name].vkFormat === 44) raw.reverse();
                    assert.deepEqual(p.vulkan[name], name === 'after' ? raw : raw.map(v => v / 255));
                }
                for (const source of [p.legacy, p.vulkan, p.ideal]) {
                    const expected = name === 'after' ? source.after :
                        source.before.map(v => Math.round(255 * Math.pow(v / 8, 1 / 2.2)));
                    assert.deepEqual(chartPreview(source, name), expected);
                }
            }
            assert.deepEqual(p.ideal.before, m.inputs[i]);
            assert.deepEqual(p.legacy.before, m.inputs[i].map(v => Math.round(255 * Math.min(v,1)) / 255));
        }
        for (const [i, legacy, ideal] of [[1,0,14],[4,224,224],[7,224,249],[9,224,255],[10,224,255]]) {
            assert.equal(patches[i].legacy.after[0], legacy);
            assert.equal(patches[i].ideal.after[0], ideal);
        }
        // Distinguish a real readback from a CPU substitution even on a perfect match.
        const center = 3 * (90 * m.width + 160);
        const after = planes.after.slice();
        after[center] = 17;
        const changed = chartComparison({m, planes:{...planes, after}}, predictions);
        assert.deepEqual(changed[0].vulkan.after, [17,0,0]);
        assert.deepEqual(changed[0].legacy.after, [0,0,0]);
        assert.deepEqual(changed.slice(1), patches.slice(1));
        console.log(key, 'verified 16 centers on three sources, both stages and independent GPU readback.');
    }
    console.log(key, 'frame', m.frame, charts[index].stats);
    pixels += count;
}
console.log('Verified 4 chart manifests, 12 native planes and', pixels, 'pixels via the offline decoder.');

// Corrupt copies in memory. Recompute checksums in the last cases so that
// validation must detect the wrong contents, even for a well-formed file.
let failures = 0;
function reject(change, expected, key = keys[0]) {
    const file = key + '.json';
    const m = JSON.parse(read(file));
    const overrides = new Map();
    change(m, overrides);
    overrides.set(file, Buffer.from(JSON.stringify(m)));
    assert.throws(() => loadCharts(name => overrides.get(name) ?? read(name)), expected);
    failures++;
}
reject(m => m.version = 3, /metadata/);
reject(m => m.width++, /metadata/);
reject(m => delete m.planes.before, /metadata/);
reject(m => m.samples = 4, /metadata/);
reject(m => m.toneMapping.ev = 1, /metadata/);
reject(m => m.inputs[0][0] = 1, /metadata/);
reject(m => m.planes.before.file = '../wrong.raw', /plane description/);
reject(m => m.planes.after.vkFormat = 97, /Invalid capture plane/);
reject(m => m.planes.background.vkFormat = m.planes.after.vkFormat === 44 ? 37 : 44, /Destination format/);
reject(m => m.planes.background.bytes--, /Invalid capture plane/);
reject(m => m.gpu.deviceId = (m.gpu.deviceId ^ 1) >>> 0, /Inconsistent GPU/);
reject(m => m.frame = 1, /frame order/, keys[1]);
reject((m, files) => files.set(m.planes.after.file, Buffer.alloc(0)), /Damaged plane/);
function corrupt(name, byte, expected, update = true, key = keys[0]) {
    reject((m, files) => {
        const plane = m.planes[name];
        const bytes = read(plane.file);
        bytes[byte] ^= 32;
        if (update) plane.crc32 = crc32(bytes);
        files.set(plane.file, bytes);
    }, expected, key);
}
corrupt('after', 3, /Damaged plane/, false);
corrupt('background', 3, /Unexpected background/);
corrupt('before', 1, /scene color/);
corrupt('after', 1, /tone mapping/);
const stride = entries[3].planes.before.vkFormat === 97 ? 8 : 4;
corrupt('before', stride * (472 * 962 + 240) + 1, /scene color/, true, keys[3]);
if (stride === 8) {
    for (const value of [1, Infinity, NaN]) {
        reject((m, files) => {
            const plane = m.planes.before;
            const bytes = read(plane.file);
            // Simulate clipping or a non-finite value on the 8.0 patch.
            new DataView(bytes.buffer,bytes.byteOffset).setFloat16(8*(450*1280+800),value,true);
            plane.crc32 = crc32(bytes);
            files.set(plane.file,bytes);
        }, /scene color|Non-finite/);
    }
}
console.log('Rejected', failures, 'corrupted exports.');
