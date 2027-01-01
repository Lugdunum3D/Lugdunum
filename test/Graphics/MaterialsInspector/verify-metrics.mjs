import assert from 'node:assert/strict';
import {pixelFootprint,viewRGB,resolutionMetrics as measure} from './resolution.mjs';

const close = (a,b) => assert.ok(Math.abs(a-b)<1e-10,a+' vs '+b);
const a = new Uint8Array(3*17*9);
const b = a.map(()=>255);
const black = measure(a,a,17), white = measure(a,b,17);
assert.equal(black.exact,153);
assert.equal(black.psnr,Infinity);
assert.equal(black.ssim,1);
assert.equal(white.psnr,0);
assert.equal(white.mae,255);
assert.equal(white.rmse,255);
close(white.ssim,1/10001);
const red = Uint8Array.of(30,0,0,0,0,0);
const one = measure(red,new Uint8Array(6),2,{x:0,y:0,w:1,h:1});
close(one.rmse,Math.sqrt(300));
close(one.psnr,10*Math.log10(255**2/300));
assert.equal(one.mae,10);
const ramp = Uint8Array.from({length:300},(_,i)=>Math.floor(i/3));
const stats = measure(ramp,new Uint8Array(300),10);
assert.deepEqual([stats.p95,stats.p99,stats.max,stats.peak],[94,98,99,99]);
assert.throws(()=>measure(a,b,17,{x:16,y:1,w:2,h:1}), /region/);
assert.throws(()=>measure(a,red,17),/incompatible/i);
const pair = (x,y)=>Uint8Array.of(x,x,x,y,y,y);
const contrast = measure(pair(0,255),pair(255,0),2);
close(contrast.ssim,(7.65**2-255**2/2)/(7.65**2+255**2/2));
const layout = {renderExtent:{width:2,height:2},displayExtent:{width:6,height:5},displayArea:{x:1,y:1,width:4,height:3}};
const after = Uint8Array.from({length:90},(_,i)=>Math.floor(i/3));
const view = viewRGB({layout,after});
assert.deepEqual(Array.from(view.filter((_,i)=>!(i%3))),[7,8,9,10,13,14,15,16,19,20,21,22]);
const before = Float32Array.from([0,0,0,4,4,4,2,2,2,10,10,10]);
for(const [x,y,v] of [[0,0,0],[3,2,10],[1,1,2.5]]) {
    const f = pixelFootprint({layout,before},x,y);
    close(f.taps.reduce((s,t)=>s+t.weight,0),1);
    for (const channel of f.linear) close(channel,v);
}
console.log('PASS uniform colors, inverse contrast, RGB statistics, rank, ROI, inset, clamping and four-tap HDR weights');
