const $ = id => document.getElementById(id);
const manifest = JSON.parse($('manifest').textContent);
const chartManifest = JSON.parse($('chart-manifest')?.textContent ?? '[]');
let resolutionActive = false;
const fmt = (v, digits = 0) => v.toLocaleString('fr-FR', {maximumFractionDigits: digits, minimumFractionDigits: digits});
const clamp = (v, min, max) => Math.min(max, Math.max(min, v));
const press = (id, value) => $(id).setAttribute('aria-pressed', String(value));
const modes = {before:'Entrée', background:'Fond', after:'GPU · 0 EV', reference:'CPU · 0 EV', simulated:'Simulation EV',
               error:'Écart absolu', bands:'Classes d’écart', saturation:'Saturation'};
const stage = $('stage'), canvas = $('view'), ctx = canvas.getContext('2d', {alpha: false});
const lens = $('lens').getContext('2d');
const zooms = [1,2,4,8,16], angles = [0,10,20,30,40];
let scene = 'iron', samples = 4, bloom = false, pose = -1;
let current, wanted, busy = false, timer, direction = 1;
let zoom = 1, sx = 0, sy = 0, split = .5, x = 640, y = 360, locked = false;
let drag, previousModes = ['before','after'];
const textures = new Map();
const rowNames = ['before', 'background', 'after', 'reference', 'delta', 'simulated'];
const rows = rowNames.map(name => {
    const row = $('numbers').insertRow();
    const th = document.createElement('th');
    th.scope = 'row';
    th.append(document.createElement('i'), modes[name] || 'Écart · 0 EV');
    row.append(th);
    for (let j = 0; j < 3; j++) row.insertCell();
    return row;
});

function probe() {
    if (!current) return;
    const {m, planes, saturation} = current;
    const p = y*m.width + x, i = 3*p;
    $('x').value = x;
    $('y').value = y;
    press('pin', locked);
    $('pin').querySelector('span').textContent = locked ? 'Figé' : 'Suivi';
    $('pin').setAttribute('aria-label', locked ? 'Reprendre le suivi' : 'Verrouiller le pixel');
    const delta = [0,1,2].map(k => Math.abs(planes.after[i+k] - planes.reference[i+k]));
    rowNames.forEach((name,j) => {
        const rgb = name === 'delta' ? delta : planes[name].subarray(i,i+3);
        const floating = rgb instanceof Float32Array;
        rows[j].cells[0].firstChild.style.background = 'rgb(' + Array.from(rgb, v => floating ? v*255 : v).join(',') + ')';
        for (let c = 0; c < 3; c++) {
            const cell = rows[j].cells[c+1];
            cell.textContent = floating ? fmt(rgb[c],3) : rgb[c];
            if (floating) cell.title = String(rgb[c]);
        }
    });
    pixelSteps();
    const d = planes.error[p];
    $('note').textContent = (d === 0 ? 'RVB identiques' : d <= 1 ? 'Dans la tolérance' : 'Hors tolérance') +
        (saturation[p] ? ' · À 255, origine inconnue' : '');
    const px = (x + .5 - sx)*zoom/m.width, py = (y + .5 - sy)*zoom/m.height;
    $('target').hidden = !locked || px < 0 || px > 1 || py < 0 || py > 1;
    $('target').style.left = px*100 + '%';
    $('target').style.top = py*100 + '%';
    // Always sample the unscaled GPU output, even when neither side displays it.
    lens.fillStyle = '#0d1017';
    lens.fillRect(0,0,220,220);
    lens.imageSmoothingEnabled = false;
    lens.drawImage(texture('after'),x-5,y-5,11,11,0,0,220,220);
    lens.fillStyle = '#0003';
    for (let j = 20; j < 220; j += 20) {
        lens.fillRect(0,j,220,1);
        lens.fillRect(j,0,1,220);
    }
    lens.lineWidth = 2;
    lens.strokeStyle = '#030709';
    lens.strokeRect(98,98,24,24);
    lens.strokeStyle = '#77ffe2';
    lens.strokeRect(100,100,20,20);
}

function texture(mode) {
    if (!textures.has(mode)) {
        const surface = document.createElement('canvas');
        surface.width = current.m.width;
        surface.height = current.m.height;
        const pixels = preview(current, mode, Number($('gain').value));
        surface.getContext('2d').putImageData(new ImageData(pixels, surface.width, surface.height),0,0);
        textures.set(mode, surface);
    }
    return textures.get(mode);
}

function draw() {
    if (!current) return;
    const {width:w, height:h} = canvas;
    const cut = Math.round(w*split);
    ctx.imageSmoothingEnabled = false;
    canvas.style.imageRendering = zoom > 1 ? 'pixelated' : 'auto';
    ctx.drawImage(texture($('left').value),-sx*zoom,-sy*zoom,w*zoom,h*zoom);
    ctx.save();
    ctx.beginPath();
    ctx.rect(cut,0,w-cut,h);
    ctx.clip();
    ctx.drawImage(texture($('right').value),-sx*zoom,-sy*zoom,w*zoom,h*zoom);
    ctx.restore();
    renderMask();
    $('divider').style.left = split*100 + '%';
    $('divider').setAttribute('aria-valuenow', Math.round(split*100));
    $('divider').setAttribute('aria-valuetext', Math.round(split*100) + ' % à gauche');
}

function moveView(a,b) {
    sx = clamp(Math.round(a),0,Math.floor(canvas.width*(1-1/zoom)));
    sy = clamp(Math.round(b),0,Math.floor(canvas.height*(1-1/zoom)));
    draw();
    probe();
}
function setZoom(value, u = .5, v = .5) {
    const dx = canvas.width * (1/zoom - 1/value), dy = canvas.height * (1/zoom - 1/value);
    zoom = value;
    for (const z of zooms) press('z'+z, z === zoom);
    moveView(sx + u*dx, sy + v*dy);
}
function stepZoom(step, u, v) {
    setZoom(zooms[clamp(zooms.indexOf(zoom)+step,0,zooms.length-1)],u,v);
}
function focusPixel() {
    // Keep the selected pixel clear of the split handle at high zoom.
    const anchor = Math.abs(split - .5) < .1 ? split + .13 : .5;
    moveView(x - canvas.width*anchor/zoom, y - canvas.height/(2*zoom));
}
function locate(a,b) {
    if (!current) return;
    x = clamp(Math.round(a),0,canvas.width-1);
    y = clamp(Math.round(b),0,canvas.height-1);
    locked = true;
    if (x < sx || x >= sx+canvas.width/zoom || y < sy || y >= sy+canvas.height/zoom) {
        focusPixel();
    } else probe();
}
function jump(index) {
    if (index < 0) return;
    stop();
    locate(index % canvas.width, Math.floor(index/canvas.width));
    setZoom(8);
    focusPixel();
}

function sources(a = $('left').value, b = $('right').value) {
    $('left').value = a;
    $('right').value = b;
    const has = mode => a === mode || b === mode;
    press('pairEV',a === 'after' && b === 'simulated');
    press('compare', a === 'after' && b === 'reference');
    press('diff', has('bands'));
    $('amplitude').hidden = !has('error');
    const l = $('legend');
    l.replaceChildren();
    const item = (label, rgb) => {
        const span = document.createElement('span');
        if (rgb) {
            const swatch = document.createElement('i');
            swatch.style.background = 'rgb(' + rgb.join(',') + ')';
            span.append(swatch);
        }
        span.append(label);
        l.append(span);
    };
    if (has('bands')) ['Identique','1 · Toléré','2 à 4','5 à 15','16 ou plus'].forEach((s,i) => item(s,bands[i]));
    if (has('saturation')) item('Entrée à 255 sur au moins un canal',[255,108,62]);
    if (has('error')) item('Gris = écart RVB maximal × ' + $('gain').value);
    if (has('simulated')) item('Simulation CPU à ' + evText() + ' · éclairage et bloom de la capture');
    if (has('background')) item(current?.m.backgroundInScene ? 'Fond témoin déjà inclus dans la scène HDR' : 'Fond ajouté après gamma');
    if (has('before') && current?.planes.before instanceof Float32Array) item('Aperçu FP16 limité à [0, 1]');
    l.hidden = !l.childElementCount;
    draw();
}

function setStats() {
    const {m, stats:s, peak, edge, clipped, planes} = current;
    const n = m.width*m.height;
    const pct = v => v === n ? '100 %' : (v/n >= .99995 ? '> 99,99 %' : fmt(v*100/n,2) + ' %');
    $('exact').textContent = pct(s.exact);
    $('exact').title = fmt(s.exact) + ' / ' + fmt(n);
    $('within').textContent = pct(n-s.overOne);
    $('within').title = fmt(s.overOne) + ' pixels hors tolérance';
    $('within').classList.toggle('warn',s.overOne > 0);
    $('max').textContent = s.maxError + ' / 255';
    $('mae').textContent = fmt(s.sumAbsoluteError/(3*n),4);
    $('clipped').textContent = planes.before instanceof Uint8Array ? fmt(clipped) : 'FP16';
    $('edge').disabled = edge < 0;
    $('peak').disabled = peak < 0;
    $('hot').disabled = !clipped;
    const format = f => ({44:'BGRA8',37:'RGBA8',97:'RGBA16F'})[f];
    $('info').textContent = manifest.length + ' captures · ' + m.width + ' × ' + m.height;
    $('frame').textContent = m.key + '  /  Image ' + m.frame + '  /  ' + format(m.planes.before.vkFormat) +
        ' → ' + format(m.planes.after.vkFormat);
    const t = m.toneMapping;
    $('details').textContent = t.curve + ' · Gain ' + t.gain + ' · Blanc ' + t.white + ' · Gamma ' + t.gamma +
        ' · ' + t.ev + ' EV · ' + fmt(s.partial) + ' pixels de contour MSAA.';
}

function controls() {
    const allowed = scene === 'iron' && !bloom;
    press('grid', !resolutionActive && !lab && scene === 'grid');
    press('iron', !resolutionActive && !lab && scene === 'iron');
    press('one', samples === 1);
    press('four', samples === 4);
    $('bloom').checked = bloom;
    $('orbit').hidden = !allowed;
    $('home').hidden = !allowed;
    press('home', pose < 0);
    $('availability').hidden = allowed;
    $('availability').textContent = scene === 'grid' ? 'Caméra fixe · 49 sphères' : 'Orbite disponible sans bloom';
    angles.forEach((v,i) => press('angle'+v, pose === i));
    $('play').querySelector('use').setAttribute('href',timer ? '#pauseIcon' : '#playIcon');
    $('play').setAttribute('aria-label',timer ? 'Pause' : 'Lire l’orbite');
    $('play').title = $('play').getAttribute('aria-label');
}

async function decode(index) {
    const m = manifest[index];
    const planes = await decodePayload(m, $('data-'+index).textContent);
    return {m, planes, ...inspect(planes)};
}

async function decodeChart(index) {
    const m = chartManifest[index];
    if (!m) throw Error('Missing Vulkan chart ' + index);
    return {m, planes:await decodePayload(m, $('chart-data-'+index).textContent)};
}

// Serialize decompression and discard stale results on rapid input. Keep only
// the last displayed capture and its previews, including during playback.
async function selectFrame() {
    controls();
    const name = pose < 0 ? 'home' : 'orbit-' + angles[pose];
    wanted = manifest.findIndex(m => m.scene === scene && m.samples === samples && m.bloom === bloom && m.pose === name);
    if (busy) return;
    busy = true;
    $('failure').hidden = true;
    const delayed = setTimeout(() => $('loading').hidden = false, 150);
    try {
        while (!current || current.m !== manifest[wanted]) {
            const index = wanted;
            const decoded = await decode(index);
            if (resolutionActive) return;
            if (wanted !== index) continue;
            current = decoded;
            const {width, height} = current.m;
            if (canvas.width !== width || canvas.height !== height) {
                canvas.width = width;
                canvas.height = height;
                stage.style.aspectRatio = width + ' / ' + height;
                x = Math.floor(width/2);
                y = Math.floor(height/2);
                locked = false;
                area = null;
                sx = sy = 0;
            }
            $('x').max = width-1;
            $('y').max = height-1;
            textures.clear();
            recomputeEV();
            setStats();
            updateAnalysis();
            sources();
            probe();
            stage.dataset.capture = current.m.key;
        }
    } catch (e) {
        stop();
        $('failure').textContent = 'Impossible de lire cette capture. ' + e.message;
        $('failure').hidden = false;
        delete stage.dataset.capture;
        console.error(e);
    } finally {
        clearTimeout(delayed);
        $('loading').hidden = true;
        busy = false;
    }
}
function stop() {
    clearInterval(timer);
    timer = null;
    controls();
}
function selectPose(i) {
    stop();
    pose = i;
    selectFrame();
}
function togglePlay() {
    if (timer) { stop(); return; }
    if (scene !== 'iron' || bloom) return;
    if (pose < 0) pose = 0;
    direction = pose === angles.length-1 ? -1 : 1;
    timer = setInterval(() => {
        if (busy) return;
        if (pose === 0) direction = 1;
        if (pose === angles.length-1) direction = -1;
        pose += direction;
        selectFrame();
    },550);
    selectFrame();
}

for (const name of ['grid','iron']) $(name).onclick = () => {
    const returning = lab && scene === name;
    showLab(false);
    if (returning && current) return;
    scene = name;
    selectPose(-1);
};
$('one').onclick = () => { samples = 1; selectFrame(); };
$('four').onclick = () => { samples = 4; selectFrame(); };
$('bloom').onchange = () => { bloom = $('bloom').checked; selectPose(-1); };
$('home').onclick = () => selectPose(-1);
$('play').onclick = togglePlay;
$('prev').onclick = () => selectPose(pose <= 0 ? angles.length-1 : pose-1);
$('next').onclick = () => selectPose((pose+1) % angles.length);
function choice(parent, id, label, handler) {
    const b = document.createElement('button');
    b.id = id;
    b.textContent = label;
    b.onclick = handler;
    $(parent).append(b);
}
angles.forEach((v,i) => choice('angles','angle'+v,v+'°',() => selectPose(i)));
zooms.forEach(z => choice('zoom','z'+z,z+'×',() => {
    setZoom(z);
    if (locked) focusPixel();
}));
for (const id of ['left','right']) {
    for (const [key,label] of Object.entries(modes)) $(id).add(new Option(label,key));
    $(id).onchange = () => sources();
}
$('gain').onchange = () => { textures.delete('error'); sources(); };
$('swap').onclick = () => sources($('right').value, $('left').value);
$('compare').onclick = () => {
    if (split === 0 || split === 1) split = .5;
    sources('after','reference');
};
$('diff').onclick = () => {
    if (split === 0 || split === 1) split = .5;
    const pair = [$('left').value, $('right').value];
    if (pair.includes('bands')) sources(...previousModes);
    else { previousModes = pair; sources('after','bands'); }
};
$('fit').onclick = () => { split = .5; setZoom(1); };
$('pin').onclick = () => { locked = !locked; probe(); };
$('edge').onclick = () => current && jump(current.edge);
$('peak').onclick = () => current && jump(current.peak);
$('hot').onclick = () => current && jump(current.saturation.indexOf(1));
for (const name of ['x','y']) {
    $(name).onchange = () => locate(Number($('x').value),Number($('y').value));
    $(name).onfocus = () => { locked = true; probe(); };
}
$('help').onclick = () => { stop(); $('guide').showModal(); };

function coordinates(event) {
    const r = stage.getBoundingClientRect();
    return [(event.clientX-r.left)/r.width, (event.clientY-r.top)/r.height];
}
function follow(u,v) {
    x = clamp(Math.floor(sx+u*canvas.width/zoom),0,canvas.width-1);
    y = clamp(Math.floor(sy+v*canvas.height/zoom),0,canvas.height-1);
    probe();
}
stage.onpointerdown = e => {
    if (drag || e.button !== 0 || !current) return;
    const [u,v] = coordinates(e);
    drag = {id:e.pointerId, split:$('divider').contains(e.target), u,v,sx,sy, moved:false};
    stage.setPointerCapture(e.pointerId);
};
stage.onpointermove = e => {
    const [u,v] = coordinates(e);
    if (!drag) {
        if (!locked && current && !$('divider').contains(e.target)) follow(u,v);
        return;
    }
    if (drag.id !== e.pointerId) return;
    if (drag.split) { split = clamp(u,0,1); draw(); return; }
    const dx = drag.u-u, dy = drag.v-v;
    if (Math.hypot(dx*stage.clientWidth,dy*stage.clientHeight) > 3) drag.moved = true;
    if (drag.moved && zoom > 1) {
        stage.classList.add('moving');
        moveView(drag.sx + dx*canvas.width/zoom,drag.sy + dy*canvas.height/zoom);
    }
};
stage.onpointerup = e => {
    if (drag?.id !== e.pointerId) return;
    if (!drag.split && !drag.moved) {
        locked = true;
        follow(...coordinates(e));
    }
    drag = null;
    stage.classList.remove('moving');
};
stage.onlostpointercapture = e => {
    if (drag?.id === e.pointerId) { drag = null; stage.classList.remove('moving'); }
};
stage.addEventListener('wheel',e => {
    if (e.ctrlKey || !e.deltaY) return;
    e.preventDefault();
    stepZoom(Math.sign(-e.deltaY),...coordinates(e));
},{passive:false});

const arrows = {ArrowLeft:[-1,0],ArrowRight:[1,0],ArrowUp:[0,-1],ArrowDown:[0,1]};
document.addEventListener('keydown', e => {
    if (resolutionActive || lab || e.ctrlKey || e.metaKey || e.altKey || $('guide').open || e.target.matches('input,select')) return;
    const key = e.key.toLowerCase();
    if (e.target === $('divider') && ['ArrowLeft','ArrowRight','End','Home'].includes(e.key)) {
        split = key === 'home' ? 0 : key === 'end' ? 1 : clamp(split+arrows[e.key][0]*.01,0,1);
        draw();
    } else if (arrows[e.key]) {
        const [a,b] = arrows[e.key];
        locate(x+a,y+b);
    } else if (key === 'escape') { locked = false; probe(); }
    else if (key === ' ' && !e.target.matches('button')) togglePlay();
    else if (key === 'd') $('diff').click();
    else if (key === 'r') $('fit').click();
    else if (key === '+' || key === '=') stepZoom(1);
    else if (key === '-') stepZoom(-1);
    else if (['a','b','c'].includes(key)) {
        split = {a:1, b:0, c:.5}[key];
        draw();
    } else return;
    e.preventDefault();
});
document.addEventListener('visibilitychange', () => { if (document.hidden) stop(); });
function startInspector() {
    setupEV();
    sources(...previousModes);
    setZoom(1);
    if ($('resolution-manifest')) setupResolution();
    else if (chartManifest.length) showLab(true);
    else selectFrame();
}
