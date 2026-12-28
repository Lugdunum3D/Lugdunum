// Group the 16 patch centers on a shared axis. Keep exact linear/SDR
// values in the probe. Only the histogram uses intervals.
export function chartBin(value, plane) {
    return plane === 'after' ? Math.floor(value / 4) : Math.min(63, Math.floor(value * 8));
}

export function chartAnalysis(patches, component, plane) {
    const pick = rgb => component === 'max' ? Math.max(...rgb) : rgb[component];
    const bins = {legacy:new Map(), vulkan:new Map(), ideal:new Map()};
    const losses = {quantized:[], clipped:[], white:[], mismatch:[]};
    const rows = patches.map((patch,i) => {
        const source = key => {
            const s = patch[key];
            const bucket = chartBin(pick(s[plane]), plane);
            if (!bins[key].has(bucket)) bins[key].set(bucket,[]);
            bins[key].get(bucket).push(i);
            // Do not reconstruct the shader's intermediate values from its inputs.
            const step = name => s.steps ? pick(s.steps.map(c => c[name])) : null;
            return {
                input:pick(patch.input), stored:pick(s.before), exposed:step('exposed'),
                mapped:step('mapped'), encoded:step('encoded'), sdr:pick(s.after), bucket
            };
        };
        const legacy = source('legacy'), vulkan = source('vulkan'), ideal = source('ideal');
        const storageError = Math.round(255 * (vulkan.stored - legacy.stored));
        const outputError = vulkan.sdr - legacy.sdr;
        if (legacy.input <= 1 && legacy.input !== legacy.stored) losses.quantized.push(i);
        if (legacy.input > 1) losses.clipped.push(i);
        if (ideal.sdr === 255) losses.white.push(i);
        if (storageError || outputError) losses.mismatch.push(i);
        return {legacy, vulkan, ideal, storageError, outputError};
    });
    const peak = Math.max(...Object.values(bins).flatMap(b => Array.from(b.values(), ids => ids.length)));
    return {rows, bins, peak, losses};
}
