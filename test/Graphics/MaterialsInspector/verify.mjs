// Independent checks against the exported files. No browser or Vulkan device needed.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {exposureModel, simulate} from './exposure.mjs';
import {distribution, simulationStats, measure, region, inputBin, OBJECT, EDGE, BACKGROUND} from './histograms.mjs';
import {join} from 'node:path';
import {gunzipSync} from 'node:zlib';
import {decodePayload, inspect, unpack, preview, planeNames} from './pixels.mjs';

const [, , directory, report] = process.argv;
if (!directory || !report) throw Error('Usage: node verify.mjs <captures> <report.html>');

// Synthetic channel order, half floats above one and every error class.
const tiny = {version: 1, origin: 'top-left', packed: true, width: 1, height: 1, planes: {
    before: {vkFormat: 97, bytes: 8}, background: {vkFormat: 44, bytes: 4},
    after: {vkFormat: 37, bytes: 4}, reference: {channels: 'RGB'}, error: {channels: 'maxAbsRGB'}
}};
const bytes = Uint8Array.from([0,72,0,68,0,48,0,60,6,4,3,255,46,53,65,255,46,53,65,0]);
const pixel = unpack(tiny, bytes);
assert.deepEqual([...pixel.before], [8,4,0.125]);
assert.deepEqual([...pixel.background], [3,4,6]);
assert.deepEqual([...pixel.after], [46,53,65]);
const black = {...pixel, before:new Float32Array(3)};
assert.deepEqual([...simulate(black,exposureModel(0))], [3,4,6]);
assert.deepEqual([...simulate({...black,backgroundInScene:true},exposureModel(0))], [0,0,0]);
assert.throws(() => unpack(tiny, bytes.subarray(1)), /length/);
assert.throws(() => inspect({...pixel, error: [1]}), /mismatch/);
const test = {planes: {error: [0,1,2,4,5,15,16,255]}};
assert.deepEqual([...preview(test, 'bands')].filter((_,i) => i%4 === 1), [0,143,222,222,141,141,53,53]);
assert.deepEqual([...preview(test, 'error', 32)].filter((_,i) => i%4 === 0), [0,32,64,128,160,255,255,255]);

// An inclusive, reversed, clipped rectangle and the three Materials coverage classes.
assert.deepEqual(region([6.5,-1],[1,2],4,2), {x0:1,y0:0,x1:3,y1:1});
const roi = region([1,0],[1,0],2,2);
const sample = {
    before: [0,0,0, 255,0,0, 0,255,0, 255,255,255],
    after: [0,0,0, 255,1,4, 2,1,44, 255,255,255],
    reference: [0,0,0, 255,4,0, 2,1,44, 255,255,255],
    background: [3,4,6, 2,3,4, 0,0,0, 0,0,0], error: [0,4,0,0]
};
const dims = {width:2,height:2};
const one = measure(dims,sample,roi,EDGE);
assert.equal(one.n,1);
assert.equal(one.rmse,Math.sqrt(25/3));
assert.equal(one.mae,7/3);
assert.equal(one.before.y[54],1);
assert.equal(one.error.max[4],1);
assert.equal(measure(dims,sample,null,OBJECT).n,2);
assert.equal(measure(dims,sample,null,BACKGROUND).n,1);
const empty = measure(dims,sample,roi,OBJECT);
assert.equal(empty.rmse,null);
assert.equal(distribution(empty.after.max),null);
assert.equal(distribution(measure(dims,sample).before.r).median,0);
const ranks = distribution(Array(1000).fill(1));
assert.deepEqual([ranks.min,ranks.mean,ranks.median,ranks.p95,ranks.p99,ranks.p999,ranks.max],[0,499.5,499,949,989,998,999]);
assert.deepEqual([0,2**-24,2**-16,1,65504].map(x=>inputBin(x,true)),[0,1,2,129,255]);
assert.equal(measure(tiny,pixel).before.max[inputBin(8,true)],1);
assert.throws(()=>inputBin(Infinity,true));
assert.throws(()=>inputBin(-1,true));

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
    const planes = await decodePayload(m, text);
    const data = {planes, ...inspect(planes)};
    const n = m.width*m.height;
    assert.equal(clipped,data.clipped);
    for (const [name,v] of Object.entries(data.stats)) assert.equal(v,m.stats[name], key + ' ' + name);
    // Recompute the errors and check the actual preview bytes against the
    // files in their native order, separately from the inspector decoder.
    const gpu = preview(data,'after'), cpu = preview(data,'reference');
    const bgra = m.planes.after.vkFormat === 44;
    const saved = planeNames.map(name => planes[name].slice());
    const atZero = simulate(planes,exposureModel(0,m.toneMapping));
    assert.ok(atZero.every((v,i) => v === planes.reference[i]),key + ' CPU reference differs at 0 EV');
    const low = simulate(planes,exposureModel(-2,m.toneMapping));
    const highEV = simulate(planes,exposureModel(2,m.toneMapping));
    assert.ok(atZero.every((v,i) => low[i]<=v && v<=highEV[i]));
    for (const rgb of [low, atZero, highEV]) {
        const {bins,white} = simulationStats(m,planes,rgb);
        const simulated = measure(m,{...planes,after:rgb});
        assert.deepEqual(bins,simulated.after);
        assert.equal(white,simulated.white);
    }
    assert.deepEqual(simulate(planes,exposureModel(0,m.toneMapping)),atZero);
    planeNames.forEach((k,i) => assert.deepEqual(planes[k],saved[i]));
    const h = measure(m,planes);
    const histogram = () => new Uint32Array(256);
    const channels = () => ({r:histogram(),g:histogram(),b:histogram(),max:histogram()});
    const expected = {before:{...channels(),y:histogram()},after:channels(),error:{max:histogram()}};
    let total = 0, identical = 0, high = 0, squares = 0, full = 0, white = 0;
    const unorm = m.planes.before.vkFormat !== 97;
    const red = m.planes.before.vkFormat === 44 ? 2 : 0;
    for (let p = 0; p < n; p++) {
        let max = 0;
        const j = 4*p;
        if (unorm) {
            const r = files[0][j+red], g = files[0][j+1], b = files[0][j+2-red];
            expected.before.r[r]++;
            expected.before.g[g]++;
            expected.before.b[b]++;
            expected.before.y[Math.floor((r*2126 + g*7152 + b*722 + 5000)/10000)]++;
            expected.before.max[Math.max(r,g,b)]++;
            full += r+g+b === 765;
        }
        expected.after.r[files[2][j+(bgra?2:0)]]++;
        expected.after.g[files[2][j+1]]++;
        expected.after.b[files[2][j+(bgra?0:2)]]++;
        expected.after.max[Math.max(files[2][j],files[2][j+1],files[2][j+2])]++;
        white += files[2][j]+files[2][j+1]+files[2][j+2] === 765;
        for (let c = 0; c < 3; c++) {
            const value = files[2][4*p + (bgra ? 2-c : c)], ref = files[3][3*p+c];
            if (gpu[4*p+c] !== value || cpu[4*p+c] !== ref) throw Error('Preview mismatch ' + key + ' ' + p);
            const d = Math.abs(value-ref);
            max = Math.max(max,d);
            total += d;
            squares += d*d;
        }
        if (max !== files[4][p]) throw Error('Error mismatch ' + key + ' ' + p);
        expected.error.max[max]++;
        identical += max === 0;
        high += max > 1;
    }
    if (unorm) assert.deepEqual(h.before,expected.before);
    assert.deepEqual(h.after,expected.after);
    assert.deepEqual(h.error,expected.error);
    assert.equal(h.white,white);
    assert.equal(h.full,full);
    assert.equal(h.edge,m.stats.partial);
    assert.equal(h.rmse,Math.sqrt(squares/(3*n)));
    assert.equal(h.mae,total/(3*n));
    assert.equal(identical,m.stats.exact);
    assert.equal(high,m.stats.overOne);
    assert.equal(high,0,key + ' exceeds the one-code RGB tolerance');
    assert.equal(total,m.stats.sumAbsoluteError);
    pixels += n; exact += identical; over += high; partial += data.stats.partial; sum += total;
}
console.log('Verified all 18 manifests and 90 planes, including exposure, immutability, previews, histograms, errors, MAE and RMSE.');
console.log({pixels, exact, over, partial, meanAbsoluteError: sum/(pixels*3)});
