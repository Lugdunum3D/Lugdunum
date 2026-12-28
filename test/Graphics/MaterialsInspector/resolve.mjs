// Vulkan standard 4x locations relative to the upper-left corner of one
// pixel. The exports contain only resolved pixels, never per-sample colors.
export const standard4x = [[3/8,1/8],[7/8,3/8],[1/8,5/8],[5/8,7/8]];

export function chartBoundaries(m) {
    if (m.width !== 962 || m.height !== 540) throw Error('Expected a 962 × 540 chart');
    const boundaries = [];
    for (const col of [1,3,2]) {
        for (let row=0; row<4; row++) {
            const right = 4*row+col;
            boundaries.push({
                row, col, line:m.width*col/4, y:Math.floor((row+0.5)*m.height/4),
                left:m.inputs[right-1], right:m.inputs[right]
            });
        }
    }
    return boundaries;
}

export function leftSamples(line, x, standard) {
    if (line <= x) return 0;
    if (line >= x+1) return 4;
    if (!standard) return null;
    return standard4x.filter(([sx]) => sx < line-x).length;
}

export function edgePixel(frame, x, y) {
    const {width,height} = frame.m;
    if (!Number.isInteger(x) || !Number.isInteger(y) || x<0 || y<0 || x>=width || y>=height) {
        throw RangeError('Pixel outside chart');
    }
    const start = 3*(y*width+x);
    const rgb = plane => Array.from(plane.subarray(start,start+3));
    return {before:rgb(frame.planes.before), after:rgb(frame.planes.after)};
}

// The engine reference uses equal weights and rounds half codes upward.
// Actual UNORM resolves can differ. Keep the unrounded mean for diagnosis.
export function resolveModels(edge, count, encode) {
    if (count === null) return null;
    if (!Number.isInteger(count) || count<0 || count>4) throw RangeError('Invalid sample count');
    const mix = (a,b) => (count*a+(4-count)*b)/4;
    const clip = v => Math.min(1,Math.max(0,v));
    const byte = v => Math.round(255*clip(v));
    const blend = f => edge.left.map((v,i) => mix(f(v),f(edge.right[i])));
    const linear = blend(v => v);
    const clipped = blend(clip);
    const mean = blend(byte);
    const stored = mean.map(Math.round);
    const late = blend(v => encode(byte(v)/255)).map(Math.round);
    return {
        legacy:{before:stored, after:stored.map(v => encode(v/255))},
        ideal:{before:linear, after:linear.map(v => encode(v))},
        late, mean, clipped
    };
}
