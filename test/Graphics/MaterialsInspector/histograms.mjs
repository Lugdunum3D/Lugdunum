// Native coordinates, inclusive endpoints. Coverage is specific to Materials:
// covered samples write black, the clear color rounds to (3, 4, 6).
export const OBJECT = 1, EDGE = 2, BACKGROUND = 4, ALL = 7;
export function coverage(bg, i) {
    if (!(bg[i] | bg[i+1] | bg[i+2])) return OBJECT;
    return bg[i] === 3 && bg[i+1] === 4 && bg[i+2] === 6 ? BACKGROUND : EDGE;
}

export function region(a, b, width, height) {
    const clip = (v, size) => Math.min(size-1, Math.max(0, Math.floor(v)));
    return {x0: clip(Math.min(a[0], b[0]), width), x1: clip(Math.max(a[0], b[0]), width),
            y0: clip(Math.min(a[1], b[1]), height), y1: clip(Math.max(a[1], b[1]), height)};
}

// The UNORM8 axis is exact. The optional FP16 input uses a separate zero
// bin, a positive underflow bin and 254 logarithmic bins from -16 to +16 EV.
export function inputBin(value, floating) {
    if (!floating) return Math.round(value);
    if (!Number.isFinite(value) || value < 0) throw Error('Invalid linear intensity');
    if (!value) return 0;
    if (value < 2 ** -16) return 1;
    return Math.min(255, 2 + Math.floor((Math.log2(value) + 16) * 254/32));
}

function luminance(r,g,b) {
    return (2126*r + 7152*g + 722*b) / 10000;
}

export function binAt(planes, plane, channel, p) {
    if (plane === 'error') return planes.error[p];
    const data = planes[plane], i = 3*p;
    const r = data[i], g = data[i+1], b = data[i+2];
    const v = channel === 'max' ? Math.max(r,g,b) : channel === 'y' ? luminance(r,g,b) :
              channel === 'r' ? r : channel === 'g' ? g : b;
    return inputBin(v, data instanceof Float32Array);
}

export function distribution(bins) {
    let n = 0, sum = 0;
    for (let v = 0; v < bins.length; v++) {
        n += bins[v];
        sum += v * bins[v];
    }
    if (!n) return null;
    const rank = (q) => {
        let remaining = Math.ceil(n*q);
        for (let i = 0; i < bins.length; i++) {
            remaining -= bins[i];
            if (remaining <= 0) return i;
        }
    };
    return {n, min: bins.findIndex(v => v > 0), mean: sum/n, median: rank(.5),
            p95: rank(.95), p99: rank(.99), p999: rank(.999), max: rank(1)};
}

// Only the simulated output depends on EV. Keep all measured distributions
// and GPU/reference errors invariant when the exposure slider moves.
export function simulationStats(m, planes, rgb, roi = null, mask = ALL) {
    const hist = () => new Uint32Array(256);
    const bins = {r:hist(), g:hist(), b:hist(), max:hist()};
    const {x0, y0, x1, y1} = roi || {x0:0, y0:0, x1:m.width-1, y1:m.height-1};
    let white = 0;
    for (let y=y0; y<=y1; y++) {
        for (let p=y*m.width+x0, end=y*m.width+x1; p<=end; p++) {
            const i = 3*p;
            if (!(mask & coverage(planes.background,i))) continue;
            const r = rgb[i], g = rgb[i+1], b = rgb[i+2];
            bins.r[r]++; bins.g[g]++; bins.b[b]++;
            bins.max[Math.max(r,g,b)]++;
            white += r === 255 && g === 255 && b === 255;
        }
    }
    return {bins, white};
}

export function measure(m, planes, roi = null, mask = ALL) {
    const {before, background, after, reference, error} = planes;
    const fp = before instanceof Float32Array;
    const bins = () => new Uint32Array(256);
    const channels = () => ({r: bins(), g: bins(), b: bins(), max: bins()});
    const src = {...channels(), y: bins()}, dst = channels(), dif = bins();
    const {x0, y0, x1, y1} = roi || {x0:0, y0:0, x1:m.width-1, y1:m.height-1};
    let n = 0, squared = 0, absolute = 0, white = 0, full = 0, edge = 0, bg = 0;
    for (let y = y0; y <= y1; y++) {
        for (let p = y*m.width+x0, end = y*m.width+x1; p <= end; p++) {
            const i = 3*p, type = coverage(background,i);
            if (!(type & mask)) continue;
            n++;
            edge += type === EDGE;
            bg += type === BACKGROUND;
            const r = before[i], g = before[i+1], b = before[i+2];
            src.r[inputBin(r,fp)]++;
            src.g[inputBin(g,fp)]++;
            src.b[inputBin(b,fp)]++;
            src.y[inputBin(luminance(r,g,b),fp)]++;
            src.max[inputBin(Math.max(r,g,b),fp)]++;
            full += !fp && r === 255 && g === 255 && b === 255;
            const a = after[i], h = after[i+1], k = after[i+2];
            dst.r[a]++; dst.g[h]++; dst.b[k]++;
            dst.max[Math.max(a,h,k)]++;
            white += a === 255 && h === 255 && k === 255;
            dif[error[p]]++;
            for (let c = i; c < i+3; c++) {
                const d = after[c] - reference[c];
                squared += d*d;
                absolute += Math.abs(d);
            }
        }
    }
    return {n, fp, before:src, after:dst, error:{max:dif}, edge, bg, white, full,
            mae:n ? absolute/(3*n) : null, rmse:n ? Math.sqrt(squared/(3*n)) : null};
}
