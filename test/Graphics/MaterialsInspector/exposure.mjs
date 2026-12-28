// Keep this chart in lockstep with pbr::chart. The verification script checks
// every source and intermediate value against the C++ implementation.
export const chartInputs = [
    ...[0,0.001,0.18,0.5,1,1.2,1.5,2,2.4,4,8].map(v => [v,v,v]),
    [1,0,0], [0,1,0], [0,0,1], [4,1,0.18], [0.001,2,8]
];

export const standardCurve = {curve:'Uncharted2', gain:4.5, white:11.2, gamma:2.2, ev:0};

function uncharted(v) {
    return v * (42*v + 5) / (v*(45*v + 150) + 18);
}

export function exposureModel(ev, curve = standardCurve) {
    if (!Number.isFinite(ev) || Math.abs(ev) > 6 || curve.curve !== 'Uncharted2' || curve.ev !== 0 ||
        ![curve.gain,curve.white,curve.gamma].every(v => Number.isFinite(v) && v > 0)) {
        throw Error('Unsupported exposure or tone mapping metadata');
    }
    return {gain:curve.gain * 2**ev, divisor:uncharted(curve.white), exponent:1/curve.gamma};
}

function toByte(encoded) {
    return Math.round(255*Math.min(1,Math.max(0,encoded)));
}

export function channelAt(value, model, legacy = false, background = 0) {
    if (!Number.isFinite(value) || value < 0 || !Number.isFinite(background) || background < 0 || background > 1) {
        throw Error('Invalid channel');
    }
    const stored = legacy ? toByte(value)/255 : value;
    const exposed = stored * model.gain;
    const mapped = uncharted(exposed) / model.divisor;
    const encoded = mapped ** model.exponent;
    if (!Number.isFinite(encoded)) throw Error('Non-finite tone mapping result');
    return {stored, exposed, mapped, encoded, sdr:toByte(encoded + background)};
}

// Apply exposure once to the measured input, which already contains bloom
// when enabled. The destination is added in stored units after gamma.
export function simulate({before, background}, model) {
    const result = new Uint8Array(before.length);
    if (before instanceof Uint8Array) {
        const lookup = new Float64Array(256);
        for (let k = 0; k < 256; k++) lookup[k] = channelAt(k/255,model).encoded;
        for (let i = 0; i < result.length; i++) result[i] = toByte(lookup[before[i]] + background[i]/255);
    } else {
        for (let i = 0; i < result.length; i++) result[i] = channelAt(before[i],model,false,background[i]/255).sdr;
    }
    return result;
}

export function chartAt(model) {
    return chartInputs.map(input => ({
        input,
        legacy:input.map(c => channelAt(c,model,true)),
        ideal:input.map(c => channelAt(c,model))
    }));
}

// Each source exposes linear scene storage and final SDR codes. Sample the
// imported RGB planes directly, including the GPU's own rounding after gamma.
export function chartComparison({m, planes}) {
    const cpu = channels => ({
        steps: channels,
        before: channels.map(c => c.stored),
        after: channels.map(c => c.sdr)
    });
    return chartAt(exposureModel(0, m.toneMapping)).map(({input, legacy, ideal}, i) => {
        const x = Math.floor((i % 4 + 0.5) * m.width / 4);
        const y = Math.floor((Math.floor(i / 4) + 0.5) * m.height / 4);
        const offset = 3 * (y * m.width + x);
        const rgb = plane => Array.from(plane.subarray(offset, offset + 3));
        return {
            input, x, y,
            legacy: cpu(legacy),
            vulkan: {before: rgb(planes.before).map(v => v / 255), after: rgb(planes.after)},
            ideal: cpu(ideal)
        };
    });
}

// Sample the two CPU reference curves at 0 EV. Vulkan observations are
// separate points at the known patch inputs, never an interpolated GPU curve.
export function chartResponse() {
    const model = exposureModel(0);
    return Array.from({length:2049}, (_, i) => {
        const input = i / 256;
        return {input, legacy:channelAt(input,model,true).sdr, ideal:channelAt(input,model).sdr};
    });
}

// One fixed preview scale covers every linear input from 0 to 8. Never
// normalize the individual boards or re-encode measured display bytes.
export function chartPreview(source, plane) {
    return plane === 'before' ? source.before.map(v => toByte((v / 8) ** (1 / 2.2))) : source.after;
}
