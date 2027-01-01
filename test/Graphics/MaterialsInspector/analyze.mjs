import {readFileSync, readdirSync, writeFileSync} from 'node:fs';
import {join} from 'node:path';
import assert from 'node:assert/strict';
import {captureLayout, inspect, planeNames, readMaterialPlanes, unpack} from './pixels.mjs';
import {measure, coverage, distribution, ALL, OBJECT, EDGE, BACKGROUND} from './histograms.mjs';

const [, , dir, dest] = process.argv;
if (!dir || !dest) throw Error('Usage: node analyze.mjs <captures> <output-directory>');
const scopes = {frame:ALL, foreground:OBJECT|EDGE, object:OBJECT, edges:EDGE, background:BACKGROUND};
const stats = [], pairs = [];
function load(name) {
    const m = JSON.parse(readFileSync(join(dir,name+'.json'),'utf8'));
    assert.ok(captureLayout(m).full, 'The saturation study requires a native full-frame capture');
    const buffer = Buffer.concat(readMaterialPlanes(m,name,file => readFileSync(join(dir,file))));
    return {m, data:unpack(m, new Uint8Array(buffer.buffer,buffer.byteOffset,buffer.length))};
}

function compare(key, off, on) {
    const a = off.data, b = on.data;
    for (const k of ['width','height','samples','scene','pose','azimuthDegrees','fovYDegrees','toneMapping','gpu']) {
        assert.deepEqual(off.m[k],on.m[k],key+' '+k);
    }
    assert.deepEqual(a.background,b.background,key+' background changed');
    for (const [scope,mask] of Object.entries(scopes)) {
        let n=0, added=0, lost=0, kept=0, changed=0, brighter=0, darker=0, sum=0, peak=0, peakX=null, peakY=null;
        for (let i=0; i<a.before.length; i+=3) {
            if (!(coverage(a.background,i)&mask)) continue;
            n++;
            const old = Math.max(a.before[i],a.before[i+1],a.before[i+2]) === 255;
            const now = Math.max(b.before[i],b.before[i+1],b.before[i+2]) === 255;
            added += !old && now; lost += old && !now; kept += old && now;
            let hi=0, lo=0;
            for (let j=i; j<i+3; j++) {
                const d=b.after[j]-a.after[j];
                hi=Math.max(hi,d); lo=Math.min(lo,d);
                sum+=Math.abs(d);
            }
            brighter += hi>0; darker += lo<0;
            changed += hi>0 || lo<0;
            if (Math.max(hi,-lo)>peak) {
                peak=Math.max(hi,-lo);
                peakX=(i/3)%off.m.width;
                peakY=Math.floor(i/(3*off.m.width));
            }
        }
        pairs.push({key,scope,n,added,lost,kept,changed,brighter,darker,peak,peakX,peakY,meanAbsRGB:n?sum/(3*n):null});
    }
}

const keys = readdirSync(dir).filter(f => /^(grid|iron)-(1|4)x-(plain|bloom)-(home|orbit-[0-9]+)\.json$/.test(f)).sort();
assert.equal(keys.length,18);
for (const file of keys) {
    const key = file.slice(0,-5);
    const {m,data} = load(key);
    assert.ok(data.before instanceof Uint8Array, 'The saturation study requires UNORM8 input');
    const original=inspect(data);
    for (const [scope,mask] of Object.entries(scopes)) {
        const h=measure(m,data,null,mask), a=h.before, b=h.after;
        if (mask === ALL) {
            assert.equal(h.edge,m.stats.partial);
            assert.equal(h.error.max[0],m.stats.exact);
            assert.equal(h.mae,m.stats.sumAbsoluteError/(h.n*3));
            assert.equal(a.max[255],original.clipped);
        }
        const percentiles = (prefix, hist) => {
            const d=distribution(hist);
            return Object.fromEntries(['min','mean','median','p95','p99','p999','max'].map(k=>[prefix+'_'+k,d?.[k]]));
        };
        stats.push({key,scope,n:h.n,any255:a.max[255],r255:a.r[255],g255:a.g[255],b255:a.b[255],
            all255:h.full,black:a.max[0],output255:b.max[255],white:h.white,outputBlack:b.max[0],
            exact:h.error.max[0],over:h.n-h.error.max[0]-h.error.max[1],mae:h.mae,rmse:h.rmse,
            ...percentiles('input',a.max),...percentiles('Y',a.y),...percentiles('output',b.max)});
    }
    if (m.bloom) compare(key.split('-bloom')[0],load(key.replace('-bloom-','-plain-')),{m,data});
    if (m.pose==='orbit-0') {
        const home=load(key.replace('orbit-0','home'));
        for (const k of planeNames) assert.ok(data[k].every((v,i)=>v===home.data[k][i]),'Orbit origin differs');
    }
}
function csv(file,rows) {
    const columns=Object.keys(rows[0]);
    writeFileSync(join(dest,file),[columns.join(','),...rows.map(r=>columns.map(c=>r[c]).join(','))].join('\n')+'\n');
}
csv('captures.csv',stats);
csv('bloom.csv',pairs);
console.log(keys.length,'captures,',pairs.length/Object.keys(scopes).length,'pairs,',Object.keys(scopes).length,'scopes');
