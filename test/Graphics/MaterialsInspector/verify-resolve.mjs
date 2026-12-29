import assert from 'node:assert/strict';
import {channelAt, exposureModel} from './exposure.mjs';
import {chartBoundaries, chartPixel} from './chart-layout.mjs';
import {leftSamples, resolveModels, standard4x} from './resolve.mjs';

const model = exposureModel(0);
const encode = v => channelAt(v,model).sdr;
const greenBlue = {left:[0,1,0], right:[0,0,1]};
const bright = {left:[8,8,8], right:[0,0,0]};

export function checkResolveModels() {
    assert.deepEqual(standard4x.map(p => p.map(v => v*8)),[[3,1],[7,3],[1,5],[5,7]]);
    for (let n=0; n<=4; n++) {
        assert.equal(leftSamples(10+n/4,10,true),n);
        const ref = resolveModels(greenBlue,n,encode);
        const codes = [0,64,128,191,255];
        assert.deepEqual(ref.legacy.before,[0,codes[n],codes[4-n]]);
        assert.deepEqual(ref.late,[0,n*56,(4-n)*56]);
        assert.deepEqual(ref.ideal.before,[0,n/4,1-n/4]);
        const peak = resolveModels(bright,n,encode);
        assert.equal(peak.ideal.before[0],n*2);
        assert.equal(peak.legacy.before[0],codes[n]);
        const same = resolveModels({left:[0.001,0.5,8],right:[0.001,0.5,8]},n,encode);
        assert.deepEqual(same.legacy.before,[0,128,255]);
        assert.deepEqual(same.legacy.after,[0,191,224]);
        assert.deepEqual(same.ideal.after,[14,191,255]);
        assert.deepEqual(same.late,same.legacy.after);
    }
    const half = resolveModels(greenBlue,2,encode);
    assert.deepEqual(half.mean,[0,127.5,127.5]);
    assert.deepEqual(half.legacy.after,[0,191,191]);
    assert.deepEqual(half.late,[0,112,112]);
    assert.equal(resolveModels(bright,2,encode).ideal.after[0],255);
    assert.equal(leftSamples(240.5,240,false),null);
    assert.equal(leftSamples(481,480,false),4);
    assert.equal(leftSamples(481,481,false),0);
    assert.equal(resolveModels(greenBlue,null,encode),null);
    for (const n of [-1,0.5,5,NaN]) assert.throws(() => resolveModels(greenBlue,n,encode),RangeError);
}

// Check each fractional pixel against its two measured neighbors. The
// fixture allows either FP16 neighbor or UNORM8 tie direction. Independently test
// the tone map from the actual resolve to avoid compounding roundoff.
export function verifyResolve(frame) {
    const {m} = frame;
    function assertHalf(value, expected) {
        if (Math.f16round(expected) === expected) assert.equal(value,expected);
        else assert.ok(Math.abs(value-expected) < 2 ** Math.max(-24,Math.floor(Math.log2(expected))-10));
    }
    const hdr = m.planes.before.vkFormat === 97;
    const tone = v => encode(hdr ? v : v/255);
    const batch = chartBoundaries(m);
    assert.equal(batch.length,12);
    assert.deepEqual([...new Set(batch.map(b => b.line))],[240.5,721.5,481]);
    let fractional = 0, adjacent = 0, controls = 0, exact = 0, compared = 0, maxSDR = 0;
    let alternateTies = 0, toneExact = 0;
    const delta = (a,b) => Math.max(...a.map((v,i) => Math.abs(v-b[i])));
    function uniform(x,y,input) {
        const pixel = chartPixel(frame,x,y);
        if (hdr) {
            for (let c=0;c<3;c++) assertHalf(pixel.before[c], input[c]);
        } else {
            assert.ok(delta(pixel.before,input.map(v => 255*Math.min(v,1))) <= 0.5);
        }
        assert.ok(delta(pixel.after,pixel.before.map(tone)) <= 1);
        return pixel.before;
    }
    for (const edge of batch) {
        const x = Math.floor(edge.line);
        const aligned = edge.col === 2;
        for (let y=edge.row*135; y<(edge.row+1)*135; y++) {
            const left = uniform(x-1,y,edge.left);
            const right = uniform(aligned ? x : x+1,y,edge.right);
            if (aligned) { controls+=2; continue; }
            adjacent+=2;
            const p = chartPixel(frame,x,y);
            const label = m.key+' at '+x+','+y;
            if (m.samples === 1) {
                assert.ok(!delta(p.before,left) || !delta(p.before,right),label);
            } else if (m.standardSampleLocations) {
                const n = leftSamples(edge.line,x,true);
                assert.equal(n,2);
                if (hdr) {
                    // Resolve the measured left/right samples before applying the curve.
                    const mean = left.map((v,c) => (v+right[c])/2);
                    for (let c=0;c<3;c++) assertHalf(p.before[c],mean[c]);
                    const rounded = mean.map(Math.f16round);
                    const expected = rounded.map(tone);
                    if (!delta(p.before,rounded) && !delta(p.after,expected)) exact++;
                    maxSDR = Math.max(maxSDR,delta(p.after,expected));
                } else {
                    const ref = resolveModels(edge,n,encode);
                    for (let c=0;c<3;c++) {
                        const mean = (left[c]+right[c])/2;
                        assert.ok(Math.abs(p.before[c]-mean) <= 0.5,label);
                        assert.ok(Math.abs(ref.legacy.before[c]-p.before[c]) <= 1,label);
                    }
                    if (!delta(p.before,ref.legacy.before) && !delta(p.after,ref.legacy.after)) exact++;
                    else if (delta(p.before,ref.legacy.before) && p.before.every((v,c) =>
                        Math.abs(v-ref.mean[c]) <= 0.5) && !delta(p.after,p.before.map(tone))) {
                        alternateTies++;
                    }
                    maxSDR = Math.max(maxSDR,delta(p.after,ref.legacy.after));
                }
                compared++;
            } else {
                assert.equal(leftSamples(edge.line,x,false),null);
                for (let c=0;c<3;c++) {
                    assert.ok(p.before[c] >= Math.min(left[c],right[c])-1 &&
                              p.before[c] <= Math.max(left[c],right[c])+1,label);
                }
            }
            const toneError = delta(p.after,p.before.map(tone));
            assert.ok(toneError <= 1,label);
            if (!toneError) toneExact++;
            fractional++;
        }
    }
    assert.deepEqual([fractional,adjacent,controls],[1080,2160,1080]);
    assert.throws(() => chartPixel(frame,-1,0),RangeError);
    assert.throws(() => chartPixel(frame,0,m.height),RangeError);
    return {fractional,adjacent,controls,toneExact,compared,exact,alternateTies,maxSDR};
}
