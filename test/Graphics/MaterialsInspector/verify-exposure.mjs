// node verify-exposure.mjs <CSV written by reference.cpp>
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {channelAt, chartAt, chartInputs, exposureModel, simulate} from './exposure.mjs';
import {checkResolveModels} from './verify-resolve.mjs';

checkResolveModels();

const rows = readFileSync(process.argv[2],'utf8').trim().split(/\r?\n/).slice(1);
assert.equal(rows.length,121*(256+2*48+1));
let offset=0, worst=0;
const input=Uint8Array.from({length:256},(_,i)=>i);
const background=new Uint8Array(256).fill(6);
const previous = new Uint8Array(256);
const chart = chartInputs.flat();
for (let step=-60;step<=60;step++) {
    const model = exposureModel(step/10);
    const bytes=simulate({before:input,background},model);
    const patches=chartAt(model);
    const check=(kind,index,source,value) => {
        const [t,type,k,...rest]=rows[offset++].split(',');
        const [src,stored,exposed,mapped,encoded,sdr,added]=rest.map(Number);
        assert.equal(+t,step);
        assert.equal(type,kind);
        assert.equal(+k,index);
        assert.equal(src,source);
        for (const [key,ref] of Object.entries({stored,exposed,mapped,encoded})) {
            const delta=Math.abs(value[key]-ref)/Math.max(1,Math.abs(ref));
            assert.ok(delta<=1e-12,kind+' '+step+' '+index+' '+key);
            worst=Math.max(worst,delta);
        }
        assert.equal(value.sdr,sdr);
        assert.equal(channelAt(stored,model,false,6/255).sdr,added);
        if(kind==='unorm') assert.equal(bytes[index],added);
    };
    for (let i=0;i<256;i++) {
        check('unorm',i,i/255,channelAt(i/255,model));
        assert.ok(bytes[i]>=previous[i] && (!i || bytes[i]>=bytes[i-1]));
    }
    previous.set(bytes);
    for (let i=0;i<chart.length;i++) {
        for (const kind of ['legacy','ideal']) check(kind,i,chart[i],patches[Math.floor(i/3)][kind][i%3]);
    }
    check('halfMax',0,65504,channelAt(65504,model));
}
const zero=exposureModel(0);
for (const v of [NaN,Infinity,-Infinity,-.01,Number.MAX_VALUE]) assert.throws(()=>channelAt(v,zero));
for (const v of [NaN,Infinity,-Infinity,6.1,-6.1]) assert.throws(()=>exposureModel(v));
assert.throws(()=>channelAt(1,zero,false,NaN));
const low=chartAt(exposureModel(-2));
assert.deepEqual([4,7,9,10].map(i=>low[i].legacy[0].sdr),[155,155,155,155]);
assert.deepEqual([4,7,9,10].map(i=>low[i].ideal[0].sdr),[155,191,224,249]);
assert.deepEqual([...simulate({before:new Float32Array([1,2,4,8]),background:new Uint8Array(4)},exposureModel(-2))],[155,191,224,249]);
console.log({referenceRows:offset,exposureSettings:121,worstScaledError:worst});
