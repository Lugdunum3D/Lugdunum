// Independent checks against the exported files. No browser or Vulkan device needed.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {gunzipSync} from 'node:zlib';
import {inspect, unpack, preview, planeNames} from './pixels.mjs';

const [, , directory, report] = process.argv;
if (!directory || !report) throw Error('Usage: node verify.mjs <captures> <report.html>');

// Synthetic channel order, half floats above one and every error class.
const tiny = {width: 1, height: 1, planes: {
    before: {vkFormat: 97, bytes: 8}, background: {vkFormat: 44, bytes: 4},
    after: {vkFormat: 37, bytes: 4}, reference: {channels: 'RGB'}, error: {channels: 'maxAbsRGB'}
}};
const bytes = Uint8Array.from([0,72,0,68,0,48,0,60,6,4,3,255,46,53,65,255,46,53,65,0]);
const pixel = unpack(tiny, bytes);
assert.deepEqual([...pixel.before], [8,4,0.125]);
assert.deepEqual([...pixel.background], [3,4,6]);
assert.deepEqual([...pixel.after], [46,53,65]);
assert.throws(() => unpack(tiny, bytes.subarray(1)), /length/);
assert.throws(() => inspect({...pixel, error: [1]}), /mismatch/);
const test = {planes: {error: [0,1,2,4,5,15,16,255]}};
assert.deepEqual([...preview(test, 'bands')].filter((_,i) => i%4 === 1), [0,143,222,222,141,141,53,53]);
assert.deepEqual([...preview(test, 'error', 32)].filter((_,i) => i%4 === 0), [0,32,64,128,160,255,255,255]);

const html = readFileSync(report, 'utf8');
const list = JSON.parse(html.match(/id="manifest">([^<]+)</)[1]);
assert.equal(list.length, 18);
assert.equal(new Set(list.map(m => m.key)).size, 18);
let pixels = 0, exact = 0, over = 0, partial = 0, sum = 0;
for (const [index,m] of list.entries()) {
    assert.match(m.key, /^(grid|iron)-(1|4)x-(plain|bloom)-(home|orbit-[0-9]+)$/);
    const original = JSON.parse(readFileSync(join(directory, m.key + '.json'), 'utf8'));
    const {key, clipped, ...metadata} = m;
    assert.deepEqual(metadata, original);
    const start = html.indexOf('id="data-' + index + '">');
    assert.ok(start >= 0);
    const text = html.slice(html.indexOf('>',start)+1,html.indexOf('<',start));
    const packed = gunzipSync(Buffer.from(text,'base64'));
    const files = planeNames.map(k => {
        const file = original.planes[k].file;
        assert.match(file,/^[a-z0-9.-]+$/);
        return readFileSync(join(directory,file));
    });
    assert.ok(packed.equals(Buffer.concat(files)), key + ' native bytes differ');
    const planes = unpack(m, new Uint8Array(packed.buffer,packed.byteOffset,packed.byteLength));
    const data = {planes, ...inspect(planes)};
    const n = m.width*m.height;
    assert.equal(clipped,data.clipped);
    for (const [name,v] of Object.entries(data.stats)) assert.equal(v,m.stats[name], key + ' ' + name);
    // Recompute the errors and check the actual preview bytes against the
    // files in their native order, separately from the inspector decoder.
    const gpu = preview(data,'after'), cpu = preview(data,'reference');
    const bgra = m.planes.after.vkFormat === 44;
    let total = 0, identical = 0, high = 0;
    for (let p = 0; p < n; p++) {
        let max = 0;
        for (let c = 0; c < 3; c++) {
            const value = files[2][4*p + (bgra ? 2-c : c)], ref = files[3][3*p+c];
            if (gpu[4*p+c] !== value || cpu[4*p+c] !== ref) throw Error('Preview mismatch ' + key + ' ' + p);
            const d = Math.abs(value-ref);
            max = Math.max(max,d);
            total += d;
        }
        if (max !== files[4][p]) throw Error('Error mismatch ' + key + ' ' + p);
        identical += max === 0;
        high += max > 1;
    }
    assert.equal(identical,m.stats.exact);
    assert.equal(high,m.stats.overOne);
    assert.equal(total,m.stats.sumAbsoluteError);
    pixels += n; exact += identical; over += high; partial += data.stats.partial; sum += total;
}
console.log('Verified all 18 manifests and 90 planes, including CPU/GPU previews and error maps.');
console.log({pixels, exact, over, partial, meanAbsoluteError: sum/(pixels*3)});
