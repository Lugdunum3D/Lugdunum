// node verify-charts.mjs <emissive exports> <report.html>
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {crc32, gunzipSync} from 'node:zlib';
import {loadCharts} from './chart-import.mjs';
import {decodePayload} from './pixels.mjs';
import {chartComparison, chartPreview} from './exposure.mjs';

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

assert.equal(JSON.parse(block('manifest')).length, 18);
const entries = JSON.parse(block('chart-manifest'));
const keys = ['chart-1x-1280x720','chart-1x-962x540','chart-4x-1280x720','chart-4x-962x540'];
assert.deepEqual(entries.map(m => m.key), keys);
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
    assert.equal(native.length, 12 * count);
    let offset = 0;
    for (const name of ['before', 'background', 'after']) {
        const file = read(key + '.' + name + '.raw');
        assert.ok(native.subarray(offset, offset + file.length).equals(file), key + ' ' + name);
        offset += file.length;
        const rgb = planes[name], r = m.planes[name].vkFormat === 44 ? 2 : 0;
        assert.equal(rgb.length, count * 3);
        for (let p = 0; p < count; p++) {
            if (rgb[3*p] !== file[4*p+r] || rgb[3*p+1] !== file[4*p+1] || rgb[3*p+2] !== file[4*p+2-r]) {
                throw Error('RGB mismatch in ' + key + ' ' + name + ' at pixel ' + p);
            }
        }
    }
    if (m.width === 1280) {
        const patches = chartComparison({m, planes});
        assert.equal(patches.length, 16);
        for (const [i, p] of patches.entries()) {
            const x = 160 + 320 * (i % 4), y = 90 + 180 * Math.floor(i / 4);
            assert.deepEqual([p.x, p.y, p.input], [x, y, m.inputs[i]]);
            for (const name of ['before', 'after']) {
                const start = 4 * (y * m.width + x) + (name === 'before' ? 0 : 8 * count);
                const raw = Array.from(native.subarray(start, start + 3));
                if (m.planes[name].vkFormat === 44) raw.reverse();
                assert.deepEqual(p.vulkan[name], name === 'after' ? raw : raw.map(v => v / 255));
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
        const changed = chartComparison({m, planes:{...planes, after}});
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
reject(m => m.version++, /metadata/);
reject(m => m.width++, /metadata/);
reject(m => delete m.planes.before, /metadata/);
reject(m => m.samples = 4, /metadata/);
reject(m => m.toneMapping.ev = 1, /metadata/);
reject(m => m.inputs[0][0] = 1, /metadata/);
reject(m => m.planes.before.file = '../wrong.raw', /plane description/);
reject(m => m.planes.after.vkFormat = 97, /plane description/);
reject(m => m.planes.background.vkFormat = m.planes.after.vkFormat === 44 ? 37 : 44, /Destination format/);
reject(m => m.planes.background.bytes--, /plane description/);
reject(m => m.gpu.deviceId++, /Inconsistent chart set/);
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
corrupt('before', 4 * (472 * 962 + 240) + 1, /scene color/, true, keys[3]);
console.log('Rejected', failures, 'corrupted exports.');
