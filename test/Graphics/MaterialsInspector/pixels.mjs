// Shared by the offline page and the generator. RGB is always top-left, tightly
// packed and in logical channel order. Native alpha is never applied to a preview.
export const nativePlaneNames = ['before', 'background', 'after'];
export const planeNames = [...nativePlaneNames, 'reference', 'error'];
const namesFor = m => m.scene === 'emissive-chart' ? nativePlaneNames : planeNames;

// Resolve v1 geometry without mutating the archived manifest. Offsets are always in output pixels.
export function captureLayout(m) {
    const size = v => Number.isInteger(v) && v > 0 && v <= 16384;
    const same = (a,b) => a.width === b.width && a.height === b.height;
    const output = {width:m.width, height:m.height};
    if (!size(m.width) || !size(m.height) || m.origin !== 'top-left' || m.packed !== true ||
        ![1,2].includes(m.version)) throw Error('Invalid capture metadata');
    if (m.version === 1) {
        if (m.renderExtent || m.displayExtent || m.displayArea || m.upscaling || 'subTexelPrecisionBits' in m)
            throw Error('Mixed capture metadata');
        return {renderExtent:output,displayExtent:output,displayArea:{x:0,y:0,...output},upscaling:'native',full:true};
    }
    const {renderExtent:src,displayExtent:dst,displayArea:area,upscaling,subTexelPrecisionBits:bits} = m;
    if (![src,dst,area].every(d => size(d?.width) && size(d?.height)) || !same(output,dst) ||
        ![area.x,area.y].every(v => Number.isSafeInteger(v) && v >= 0) ||
        area.x + area.width > dst.width || area.y + area.height > dst.height ||
        src.width > area.width || src.height > area.height || !Number.isInteger(bits) || bits < 1 || bits > 32 ||
        upscaling !== (same(src,area) ? 'native' : 'bilinear')) throw Error('Invalid capture layout');
    return {renderExtent:src,displayExtent:dst,displayArea:area,upscaling,full:same(src,dst)};
}

export function planeSizes(m) {
    const {renderExtent,displayExtent,displayArea} = captureLayout(m);
    if (!m.planes || Object.keys(m.planes).length !== namesFor(m).length) throw Error('Invalid capture planes');
    return namesFor(m).map(name => {
        const p = m.planes[name];
        const derived = name === 'reference' || name === 'error';
        const {width,height} = derived ? displayArea : name === 'after' ? displayExtent : renderExtent;
        const n = width * height;
        const stride = name === 'reference' ? (p?.channels === 'RGB' ? 3 : 0)
            : name === 'error' ? (p?.channels === 'maxAbsRGB' ? 1 : 0)
            : p?.vkFormat === 97 && name === 'before' ? 8 : [37,44].includes(p?.vkFormat) ? 4 : 0;
        if (!stride || (m.version === 2 && (p.width !== width || p.height !== height)) ||
            ((!derived || m.version === 2) && p.bytes !== n * stride)) throw Error('Invalid capture plane ' + name);
        return n * stride;
    });
}

// Derive file names from the requested case. Never read a path supplied by a manifest.
export function readMaterialPlanes(m, key, read) {
    const sizes = planeSizes(m);
    const suffixes = ['before.raw', 'background.raw', 'after.raw', 'reference.rgb8', 'error.r8'];
    return planeNames.map((name, i) => {
        const file = key + '.' + suffixes[i];
        if (m.planes[name].file !== file) throw Error('Unexpected file for ' + file);
        const data = read(file);
        if (data.length !== sizes[i]) throw Error('Invalid length for ' + file);
        return data;
    });
}

function half(value) {
    const e = (value >> 10) & 31, f = value & 1023;
    if (e === 31) throw Error('Non-finite FP16 input');
    return (value & 32768 ? -1 : 1) * (e ? (1024 + f) * 2 ** (e - 25) : f * 2 ** -24);
}

export function unpack(m, bytes) {
    const sizes = planeSizes(m);
    if (sizes.reduce((a,b) => a + b) !== bytes.length) throw Error('Invalid capture length');
    const planes = {layout:captureLayout(m)};
    if (m.backgroundInScene) planes.backgroundInScene = true;
    let offset = 0;
    namesFor(m).forEach((name, index) => {
        const src = bytes.subarray(offset, offset + sizes[index]);
        offset += sizes[index];
        if (name === 'reference' || name === 'error') {
            planes[name] = src.slice();
            return;
        }
        const format = m.planes[name].vkFormat;
        const n = 3 * sizes[index] / (format === 97 ? 8 : 4);
        if (format === 97) {
            const pixels = planes[name] = new Float32Array(n);
            for (let i = 0, j = 0; i < n; i += 3, j += 8) {
                for (let c = 0; c < 3; c++) pixels[i + c] = half(src[j + 2*c] | (src[j + 2*c + 1] << 8));
            }
        } else {
            const pixels = planes[name] = new Uint8Array(n);
            const r = format === 44 ? 2 : 0;
            for (let i = 0, j = 0; i < n; i += 3, j += 4) {
                pixels[i] = src[j + r];
                pixels[i+1] = src[j+1];
                pixels[i+2] = src[j + 2-r];
            }
        }
    });
    return planes;
}

// Shared by the offline reader and the export verification tests.
export async function decodePayload(m, compressed) {
    const packed = Uint8Array.fromBase64 ? Uint8Array.fromBase64(compressed) :
        Uint8Array.from(atob(compressed), c => c.charCodeAt(0));
    const stream = new Blob([packed]).stream().pipeThrough(new DecompressionStream('gzip'));
    return unpack(m, new Uint8Array(await new Response(stream).arrayBuffer()));
}

export function inspect({before, background, after, reference, error, layout}) {
    const stats = {exact: 0, maxError: 0, overOne: 0, sumAbsoluteError: 0};
    const full = !layout || layout.full;
    if (full) Object.assign(stats, {partial: 0, partialOverOne: 0});
    const area = layout?.displayArea;
    const saturation = new Uint8Array(error.length);
    const bytes = before instanceof Uint8Array;
    let clipped = 0, edge = -1, peak = -1;
    for (let p = 0, i = 0; p < error.length; p++, i += 3) {
        const j = full ? i : 3 * ((area.y + Math.floor(p / area.width)) * layout.displayExtent.width + area.x + p % area.width);
        const r = Math.abs(after[j] - reference[i]);
        const g = Math.abs(after[j+1] - reference[i+1]);
        const b = Math.abs(after[j+2] - reference[i+2]);
        const d = Math.max(r, g, b);
        if (error[p] !== d) throw Error('Error plane mismatch at pixel ' + p);
        if (d > stats.maxError) { stats.maxError = d; peak = p; }
        stats.exact += d === 0;
        stats.overOne += d > 1;
        stats.sumAbsoluteError += r + g + b;
        if (!full) continue;
        if (bytes && (before[i] === 255 || before[i+1] === 255 || before[i+2] === 255)) {
            saturation[p] = 1;
            clipped++;
        }
        // Materials clears to RGB (3, 4, 6). Covered samples write black.
        const a = background[i], h = background[i+1], k = background[i+2];
        if ((a || h || k) && !(a === 3 && h === 4 && k === 6)) {
            if (edge < 0) edge = p;
            stats.partial++;
            stats.partialOverOne += d > 1;
        }
    }
    return {stats, saturation, clipped, edge, peak};
}

export const bands = [[0,0,0], [56,143,255], [255,222,63], [255,141,44], [255,53,72]];

export function preview(data, mode, gain) {
    const {planes, saturation} = data;
    const rgba = new Uint8ClampedArray(planes.error.length * 4);
    const raw = planes[mode];
    const multiplier = raw instanceof Float32Array ? 255 : 1;
    for (let p = 0, i = 0, j = 0; p < planes.error.length; p++, i += 3, j += 4) {
        const d = planes.error[p];
        if (mode === 'bands') {
            const color = bands[d <= 1 ? d : d <= 4 ? 2 : d <= 15 ? 3 : 4];
            rgba[j] = color[0]; rgba[j+1] = color[1]; rgba[j+2] = color[2];
        } else if (mode === 'error') {
            rgba[j] = rgba[j+1] = rgba[j+2] = d * gain;
        } else if (mode === 'saturation') {
            const v = planes.after[i+1] * 0.35;
            rgba[j] = saturation[p] ? 255 : v;
            rgba[j+1] = saturation[p] ? 108 : v;
            rgba[j+2] = saturation[p] ? 62 : v;
        } else {
            rgba[j] = raw[i] * multiplier;
            rgba[j+1] = raw[i+1] * multiplier;
            rgba[j+2] = raw[i+2] * multiplier;
        }
        rgba[j+3] = 255;
    }
    return rgba;
}
