// node build.mjs <Materials exports> <report.html> [--charts <emissive exports>]
import {readFileSync, writeFileSync, realpathSync} from 'node:fs';
import {join, resolve, extname} from 'node:path';
import {gzipSync} from 'node:zlib';
import {inspect, planeNames, planeSizes, unpack} from './pixels.mjs';
import {checkCaptureSource, loadCharts} from './chart-import.mjs';

const [, , source, output, option, charts] = process.argv;
if (!source || !output || extname(output).toLowerCase() !== '.html' ||
    !(process.argv.length === 4 || (process.argv.length === 6 && option === '--charts' && charts))) {
    throw Error('Usage: node build.mjs <captures> <report.html> [--charts <directory>]');
}
const directory = realpathSync(source);
const template = file => readFileSync(new URL(file, import.meta.url), 'utf8');
const manifest = [], payloads = [];
const suffixes = ['before.raw', 'background.raw', 'after.raw', 'reference.rgb8', 'error.r8'];

function embed(id, bytes) {
    const compressed = gzipSync(bytes, {level: 6});
    payloads.push('<script type="application/octet-stream" id="' + id + '">' +
        compressed.toString('base64') + '</script>');
}

function jsonBlock(id, data) {
    return '<script type="application/json" id="' + id + '">' +
        JSON.stringify(data).replaceAll('<', '\\u003c') + '</script>\n';
}

// The chart has three native planes and its own manifest. Materials keeps its 18 indices.
const chartManifest = [];
if (charts) {
    const root = realpathSync(charts);
    for (const {entry, bytes, stats} of loadCharts(file => readFileSync(join(root, file)))) {
        embed('chart-data-' + chartManifest.length, bytes);
        chartManifest.push(entry);
        console.log(entry.key, stats.exact, 'exact RGB, maximum error', stats.maxError);
    }
}

function add(scene, samples, bloom, pose, angle) {
    const key = [scene, samples + 'x', bloom ? 'bloom' : 'plain', pose].join('-');
    const m = JSON.parse(readFileSync(join(directory, key + '.json'), 'utf8'));
    if (m.version !== 1 || m.origin !== 'top-left' || m.packed !== true ||
        m.scene !== scene || m.samples !== samples || m.bloom !== bloom ||
        m.pose !== pose || m.azimuthDegrees !== angle || !Number.isSafeInteger(m.frame) || m.frame < 1 ||
        ![m.width, m.height].every(x => Number.isInteger(x) && x > 0 && x <= 16384)) {
        throw Error('Incompatible Materials capture ' + key);
    }
    checkCaptureSource(m,key,chartManifest[0] ?? manifest[0]);
    const sizes = planeSizes(m);
    const bytes = Buffer.concat(planeNames.map((name, i) => {
        const file = key + '.' + suffixes[i];
        if (m.planes[name].file !== file) throw Error('Unexpected file for ' + file);
        const data = readFileSync(join(directory, file));
        if (data.length !== sizes[i]) throw Error('Invalid length for ' + file);
        return data;
    }));
    const {stats, clipped} = inspect(unpack(m, bytes));
    for (const [field, value] of Object.entries(stats)) {
        if (m.stats[field] !== value) throw Error(key + ' statistics mismatch for ' + field);
    }
    embed('data-' + manifest.length, bytes);
    manifest.push({...m, key, clipped});
    console.log(key, stats.exact, 'exact RGB,', stats.overOne, 'over one,', clipped, 'at 255');
}

for (const scene of ['grid', 'iron']) {
    for (const samples of [1, 4]) {
        for (const bloom of [false, true]) add(scene, samples, bloom, 'home', 0);
        if (scene === 'iron') {
            for (const angle of [0, 10, 20, 30, 40]) add(scene, samples, false, 'orbit-' + angle, angle);
        }
    }
}

// Everything lives in one file so opening it offline needs no local server.
// Decompress only the selected frame. Treat JSON as data, never as markup.
const html = template('inspector.html')
    .replace('/* PIXELS */', () => template('pixels.mjs'))
    .replace('/* HISTOGRAMS */', () => template('histograms.mjs'))
    .replace('/* EXPOSURE STYLES */', () => ['exposure.css','chart-view.css','chart-analysis.css','resolve.css'].map(template).join('\n'))
    .replace('/* EXPOSURE MODEL */', () => ['exposure.mjs','chart-layout.mjs','chart-analysis.mjs','resolve.mjs'].map(template).join('\n'))
    .replace('/* UI */', () => template('inspector.js'))
    .replace('/* PLOTS */', () => template('plots.js'))
    .replace('/* EXPOSURE UI */', () => ['lab.js','chart-view.js','chart-analysis.js','resolve-view.js'].map(template).join('\n') +
        '\nstartInspector();')
    .replace('<!-- CAPTURES -->', () => jsonBlock('manifest', manifest) +
        (charts ? jsonBlock('chart-manifest', chartManifest) : '') + payloads.join('\n'));
writeFileSync(resolve(output), html);
console.log(manifest.length, 'Materials captures and', chartManifest.length, 'Vulkan charts written to', resolve(output));
