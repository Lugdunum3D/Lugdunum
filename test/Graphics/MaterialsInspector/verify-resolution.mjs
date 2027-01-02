// Offline replay of the six scaled captures and two inset views from --hdr-presentation.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {gunzipSync} from 'node:zlib';
import {checkCaptureSource} from './chart-import.mjs';
import {channelAt, exposureModel} from './exposure.mjs';
import {captureLayout, inspect, planeSizes, readMaterialPlanes, unpack} from './pixels.mjs';

const [, , directory, native, report] = process.argv;
if (!directory) throw Error('Usage: node verify-resolution.mjs <resolution> [materials [report.html]]');
const html = report && readFileSync(report,'utf8');
const block = id => {
    const start = 'id="'+id+'">';
    const index = html.indexOf(start);
    assert.notEqual(index,-1,'Missing '+id);
    return html.slice(index+start.length,html.indexOf('</script>',index));
};
const embedded = html?.includes('id="resolution-manifest"') ? JSON.parse(block('resolution-manifest')) : [];
let matched = true;
const read = name => readFileSync(join(directory,name));
let first = native && JSON.parse(readFileSync(join(native,'grid-1x-plain-home.json'),'utf8'));

// Reconstruct the reference from the recorded FP16 texels, independently of the C++ export.
function checkReference(m, planes) {
    const {before,after,reference,layout} = planes;
    const {renderExtent:src,displayArea:view,displayExtent:dst} = layout;
    const model = exposureModel(0, m.toneMapping);
    const steps = 2 ** m.subTexelPrecisionBits;
    const position = (i,n,out) => Math.max(0,Math.min(n-1,(i+0.5)*n/out-0.5));
    let outside = 0;
    for (let y=0; y<view.height; ++y) {
        const sy = position(y,src.height,view.height);
        const top = Math.floor(sy)*src.width, bottom = Math.ceil(sy)*src.width;
        const v = sy - Math.floor(sy);
        for (let x=0; x<view.width; ++x) {
            const sx = position(x,src.width,view.width);
            const left = Math.floor(sx), right = Math.ceil(sx), u = sx-left;
            const pixel = 3*(y*view.width+x);
            const output = 3*((view.y+y)*dst.width+view.x+x);
            for (let c=0; c<3; ++c) {
                const a = before[3*(top+left)+c], b = before[3*(top+right)+c];
                const d = before[3*(bottom+left)+c], e = before[3*(bottom+right)+c];
                const sample = (s,t) => {
                    const topValue = a+s*(b-a);
                    return channelAt(topValue+t*((d+s*(e-d))-topValue),model).sdr;
                };
                const code = sample(u,v), gpu = after[output+c];
                if (code !== reference[pixel+c]) throw Error('Reference mismatch at '+[x,y,c]);
                if (Math.abs(code-gpu) <= 1) continue;
                const x0 = Math.floor(u*steps)/steps, x1 = Math.ceil(u*steps)/steps;
                const y0 = Math.floor(v*steps)/steps, y1 = Math.ceil(v*steps)/steps;
                const range = [sample(x0,y0),sample(x0,y1),sample(x1,y0),sample(x1,y1)];
                if (gpu < Math.min(...range)-1 || gpu > Math.max(...range)+1) ++outside;
            }
        }
    }
    assert.equal(outside,m.stats.outsideChannels);
    assert.equal(outside,0);
}

function verify(width,height,bloom,inset) {
    const key = ['grid-1x',bloom ? 'bloom' : 'plain',inset ? 'inset' : 'home',width+'x'+height].join('-');
    const m = JSON.parse(read(key+'.json'));
    const layout = captureLayout(m);
    assert.equal(m.version,2);
    assert.ok(m.scene === 'grid' && m.pose === (inset ? 'inset' : 'home') && m.samples === 1 &&
        m.backgroundInScene === true && m.bloom === bloom && Number.isSafeInteger(m.frame) && m.frame > 0);
    assert.deepEqual(layout.renderExtent,{width,height});
    assert.deepEqual(layout.displayExtent,{width:1280,height:720});
    assert.deepEqual(layout.displayArea,inset ? {x:320,y:180,width:640,height:360} : {x:0,y:0,width:1280,height:720});
    assert.equal(m.planes.before.vkFormat,97);
    assert.equal(m.planes.background.vkFormat,m.planes.after.vkFormat);
    checkCaptureSource(m,key,first);
    first ??= m;
    if (first.version === 2) assert.equal(m.subTexelPrecisionBits,first.subTexelPrecisionBits);
    const bytes = Buffer.concat(readMaterialPlanes(m,key,read));
    const planes = unpack(m,bytes);
    if (html && !inset) {
        const base = 'grid-1x-'+(bloom?'bloom':'plain')+'-home';
        const file = name => readFileSync(join(native,name));
        const source = JSON.parse(file(base+'.json'));
        const grid = unpack(source,Buffer.concat(readMaterialPlanes(source,base,file)));
        matched &&= source.backgroundInScene && source.planes.before.vkFormat === 97 &&
            grid.background.slice(0,3).every((v,i)=>v===planes.background[i]);
    }
    if (embedded.length) {
        const index = embedded.findIndex(entry=>entry.key===key);
        assert.deepEqual(embedded[index],{...m,key});
        const payload = gunzipSync(Buffer.from(block('resolution-data-'+index),'base64'),{maxOutputLength:bytes.length});
        assert.ok(payload.equals(bytes),'Embedded planes differ for '+key);
    }
    checkReference(m,planes);
    const {stats} = inspect(planes);
    assert.deepEqual({...stats,outsideChannels:0},m.stats);
    console.log(key,stats.exact,'exact pixels, max',stats.maxError,'over one',stats.overOne,'outside',m.stats.outsideChannels);
}

for (const [w,h] of [[960,540],[853,480],[640,360]]) {
    for (const bloom of [false,true]) verify(w,h,bloom,false);
}
for (const [w,h] of [[640,360],[320,180]]) verify(w,h,false,true);
if (html) assert.equal(embedded.length,matched?8:0,'Unexpected resolution manifest');

const key = 'grid-1x-plain-inset-320x180';
const original = JSON.parse(read(key+'.json'));
for (const change of [
    m => m.version = 1, m => m.version = 3, m => m.renderExtent.width = 0,
    m => m.displayArea.x = -1, m => m.displayArea.y = 361, m => m.displayArea.width = 640.5,
    m => m.displayExtent.height++, m => m.upscaling = 'native', m => delete m.subTexelPrecisionBits,
    m => m.planes.background.height++, m => m.planes.after.width--,
    m => m.planes.reference.bytes--, m => m.planes.error.width = m.width
]) {
    const m = structuredClone(original);
    change(m);
    assert.throws(() => planeSizes(m), /Invalid capture|Mixed capture/);
}
for (const {file} of Object.values(original.planes)) {
    assert.throws(() => readMaterialPlanes(original,key,f => f === file ? read(f).subarray(1) : read(f)), /Invalid length/);
}
console.log('PASS 8 views, 13 invalid manifests and 5 truncated planes');
