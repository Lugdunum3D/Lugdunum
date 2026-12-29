// Shared by the importer and the offline inspector. The verifier keeps its
// own expected coordinates and reads native bytes independently.
export const chartSide = 4;
export const centerExtent = {width:1280, height:720};
export const edgeExtent = {width:962, height:540};

export function chartIndex(entries, {width,height}, samples) {
    return entries.findIndex(m => m.width === width && m.height === height && m.samples === samples);
}

export function chartRow(y, height) {
    return Math.floor(chartSide * y / height);
}

function center(cell, size) {
    return Math.floor((cell + 0.5) * size / chartSide);
}

export function chartBoundaries(m) {
    if (m.width !== edgeExtent.width || m.height !== edgeExtent.height) throw Error('Invalid boundary chart extent');
    const boundaries = [];
    // Fractional columns first, then the aligned control.
    for (const col of [1,3,2]) {
        for (let row = 0; row < chartSide; row++) {
            const right = chartSide * row + col;
            boundaries.push({
                row, col, line:m.width * col / chartSide, y:center(row,m.height),
                left:m.inputs[right-1], right:m.inputs[right]
            });
        }
    }
    return boundaries;
}

// Keep native units here. The scene can contain linear FP16 values or UNORM8 codes.
export function chartPixel({m,planes}, x, y) {
    if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x >= m.width || y >= m.height) {
        throw RangeError('Pixel outside chart');
    }
    const start = 3 * (y * m.width + x);
    const rgb = plane => Array.from(plane.subarray(start,start+3));
    return {before:rgb(planes.before), after:rgb(planes.after)};
}

// Compare stored linear values before tone mapping and SDR codes afterwards.
export function chartComparison(frame, predictions) {
    const cpu = steps => ({steps, before:steps.map(c => c.stored), after:steps.map(c => c.sdr)});
    return predictions.map(({input,legacy,ideal}, i) => {
        const x = center(i % chartSide,frame.m.width);
        const y = center(Math.floor(i / chartSide),frame.m.height);
        const {before,after} = chartPixel(frame,x,y);
        return {
            input, x, y, legacy:cpu(legacy), ideal:cpu(ideal),
            vulkan:{before:frame.planes.before instanceof Float32Array ? before : before.map(v => v / 255), after}
        };
    });
}
