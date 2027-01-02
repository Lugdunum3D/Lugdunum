// node build.mjs <Materials exports> <report.html> [--charts <directory>] [--resolution <directory>]
import {parseArgs} from 'node:util';
import {readFileSync, writeFileSync, realpathSync} from 'node:fs';
import {join, resolve, extname} from 'node:path';
import {gzipSync} from 'node:zlib';
import {captureLayout, inspect, readMaterialPlanes, unpack} from './pixels.mjs';
import {checkCaptureSource, loadCharts} from './chart-import.mjs';

const {positionals,values:{charts,resolution}} = parseArgs({allowPositionals:true,
    options:{charts:{type:'string'},resolution:{type:'string'}}});
const [source,output] = positionals;
if (!source || !output || extname(output).toLowerCase() !== '.html' || positionals.length !== 2) {
    throw Error('Usage: node build.mjs <captures> <report.html> [--charts <directory>] [--resolution <directory>]');
}
const directory = realpathSync(source);
const template = file => readFileSync(new URL(file, import.meta.url), 'utf8');
const manifest = [], payloads = [];
const backgrounds = new Map();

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
    if (!captureLayout(m).full || (m.version === 2 && (m.backgroundInScene !== true || m.stats?.outsideChannels !== 0)) ||
        m.scene !== scene || m.samples !== samples || m.bloom !== bloom ||
        m.pose !== pose || m.azimuthDegrees !== angle || !Number.isSafeInteger(m.frame) || m.frame < 1) {
        throw Error('Incompatible Materials capture ' + key);
    }
    checkCaptureSource(m,key,chartManifest[0] ?? manifest[0]);
    const bytes = Buffer.concat(readMaterialPlanes(m, key, file => readFileSync(join(directory,file))));
    const planes = unpack(m, bytes);
    if (scene === 'grid' && samples === 1) backgrounds.set(bloom, planes.background.slice(0,3));
    const {stats, clipped} = inspect(planes);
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

// Reuse the two native grids already embedded above. Only the eight extra frames need payloads.
const resolutionManifest = [];
if (resolution) {
    const read = file => readFileSync(join(resolution,file));
    let matched = true;
    for (const inset of [false,true]) for (const bloom of inset ? [false] : [false,true]) {
        for (const width of inset ? [640,320] : [960,853,640]) {
            const height = Math.round(width*9/16);
            const pose = inset ? 'inset' : 'home';
            const key = ['grid-1x',bloom ? 'bloom' : 'plain',pose,width+'x'+height].join('-');
            const m = JSON.parse(read(key+'.json'));
            const {renderExtent:r,displayArea:a} = captureLayout(m);
            const base = manifest.find(v => v.scene === 'grid' && v.samples === 1 && v.bloom === bloom);
            checkCaptureSource(m,key,base);
            if (m.version !== 2 || m.scene !== 'grid' || m.pose !== pose || m.bloom !== bloom || m.samples !== 1 ||
                !Number.isSafeInteger(m.frame) || m.frame < 1 ||
                r.width !== width || r.height !== height || m.width !== base.width || m.height !== base.height ||
                a.x !== (inset ? 320 : 0) || a.y !== (inset ? 180 : 0) || a.width !== (inset ? 640 : 1280) ||
                a.height !== (inset ? 360 : 720) || m.fovYDegrees !== base.fovYDegrees || m.azimuthDegrees !== 0 ||
                m.backgroundInScene !== true || m.planes.before.vkFormat !== 97 || m.stats?.outsideChannels !== 0)
                throw Error('Incompatible resolution capture '+key);
            const bytes = Buffer.concat(readMaterialPlanes(m,key,read));
            const planes = unpack(m,bytes);
            for (const [k,v] of Object.entries(inspect(planes).stats)) {
                if (m.stats[k] !== v) throw Error(key+' statistics mismatch for '+k);
            }
            // Pre-alignment v2 archives have a different clear color. Keep native replay available.
            if (!inset && (!base.backgroundInScene || base.planes.before.vkFormat !== 97 ||
                !backgrounds.get(bloom).every((v,i)=>v===planes.background[i]))) matched = false;
            embed('resolution-data-'+resolutionManifest.length,bytes);
            resolutionManifest.push({...m,key});
        }
    }
    if (!matched) {
        console.warn('Skipping A/B comparison because native and scaled backgrounds differ.');
        payloads.splice(-resolutionManifest.length);
        resolutionManifest.length = 0;
    }
}

// Everything lives in one file so opening it offline needs no local server.
// Decompress only the selected frame. Treat JSON as data, never as markup.
const html = template('inspector.html')
    .replace('<!-- RESOLUTION -->', () => resolutionManifest.length ? template('resolution.html') : '')
    .replace('/* RESOLUTION STYLES */', () => resolutionManifest.length ? template('resolution.css') : '')
    .replace('/* RESOLUTION UI */', () => resolutionManifest.length ? template('resolution.mjs')+'\n'+template('resolution.js') : '')
    .replace('/* PIXELS */', () => template('pixels.mjs'))
    .replace('/* HISTOGRAMS */', () => template('histograms.mjs'))
    .replace('/* EXPOSURE STYLES */', () => ['exposure.css','chart-view.css','chart-analysis.css','resolve.css'].map(template).join('\n'))
    .replace('/* EXPOSURE MODEL */', () => ['exposure.mjs','chart-layout.mjs','chart-analysis.mjs','resolve.mjs'].map(template).join('\n'))
    .replace('/* UI */', () => template('inspector.js'))
    .replace('/* PLOTS */', () => template('plots.js'))
    .replace('/* EXPOSURE UI */', () => ['lab.js','chart-view.js','chart-analysis.js','resolve-view.js'].map(template).join('\n') +
        '\nstartInspector();')
    .replace('<!-- CAPTURES -->', () => jsonBlock('manifest', manifest) +
        (charts ? jsonBlock('chart-manifest', chartManifest) : '') +
        (resolutionManifest.length ? jsonBlock('resolution-manifest',resolutionManifest) : '') + payloads.join('\n'));
writeFileSync(resolve(output), html);
console.log(manifest.length, 'Materials,', chartManifest.length, 'charts and', resolutionManifest.length, 'resolution captures written to', resolve(output));
