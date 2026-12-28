// Graphs and spatial filtering use the native pixel grid. Drawing the highlight
// on a separate canvas keeps both the probe and the GPU/CPU comparison intact.
const analysis = $('analysis');
const graphs = {};
const overlay = document.createElement('canvas');
const overlayContext = overlay.getContext('2d');
const maskContext = $('mask').getContext('2d');
let area = null, tracing = null, brush = null, metrics, selection = ALL, painting = false;

function barLabel(name, i) {
    if (name !== 'before' || !metrics.fp) return String(i);
    if (i === 0) return '0';
    if (i === 1) return '< −16 EV';
    return fmt(-16+(i-2)*32/254,2) + ' EV';
}
function graph(name, label, color) {
    const panel = document.createElement('div');
    panel.className = 'plot';
    const top = document.createElement('div');
    top.className = 'plotTop';
    const title = document.createElement('b');
    title.textContent = label;
    const select = document.createElement('select');
    select.id = name + 'Channel';
    select.setAttribute('aria-label','Canal · ' + label);
    const channels = {max:'Max RVB',r:'Rouge',g:'Vert',b:'Bleu'};
    if (name === 'before') channels.y = 'Y linéaire';
    for (const [id, text] of Object.entries(channels)) select.add(new Option(text,id));
    if (name === 'error') {
        select.disabled = true;
        select.options[0].text = 'Max |Δ RVB|';
    }
    select.onchange = () => refreshPlots();
    top.append(title, select);
    const chart = document.createElement('canvas');
    chart.id = name + 'Plot';
    chart.className = 'chart';
    chart.setAttribute('role','img');
    chart.title = 'Survoler pour le nombre de pixels. Glisser pour sélectionner une plage.';
    const readout = document.createElement('div');
    readout.className = 'readout';
    panel.append(top, chart, readout);
    $('plots').append(panel);
    const g = graphs[name] = {panel,label,color,select,chart,readout,name};
    const bin = event => {
        const r = chart.getBoundingClientRect();
        return clamp(Math.floor((event.clientX-r.left-1)/(r.width-2)*g.count),0,g.count-1);
    };
    let start = null;
    const update = e => {
        if (!metrics) return;
        const value = bin(e);
        if (start !== null) markRange(name,start,value);
        readout.textContent = barLabel(name,value) + ' · ' + fmt(g.bins[value]) + ' px' +
            (metrics.n ? ' · ' + fmt(100*g.bins[value]/metrics.n,2) + ' %' : '');
    };
    chart.onpointerdown = e => {
        if (!metrics || e.button !== 0) return;
        stop();
        chart.setPointerCapture(e.pointerId);
        start = bin(e);
        update(e);
    };
    chart.onpointermove = update;
    chart.onpointerup = e => { if (start !== null) update(e); start = null; };
    chart.onlostpointercapture = () => { start = null; };
    chart.onpointerleave = () => { if (start === null) describe(g); };
}
graph('before','Entrée','#77e3c5');
graph('after','GPU · 0 EV','#ffb88d');
graph('simulated','Simulation EV','#bfa4ff');
graph('error','Écart · 0 EV','#80acff');

function describe(g) {
    const end = g.bins[255];
    const text = !metrics.n ? 'Aucun pixel' : g.name === 'error' ?
        fmt(metrics.n-g.bins[0]-g.bins[1]) + ' px au-delà de 1' :
        barLabel(g.name,255) + ' · ' + fmt(end) + ' px · ' + fmt(100*end/metrics.n,2) + ' %';
    g.readout.textContent = text;
    g.chart.setAttribute('aria-label',g.label+' · '+text);
}
function paintGraph(g) {
    const chart = g.chart, c = chart.getContext('2d');
    const w = chart.clientWidth, h = chart.clientHeight;
    if (!w || !h) return;
    const scale = Math.max(2,devicePixelRatio);
    chart.width = Math.round(w*scale);
    chart.height = Math.round(h*scale);
    c.scale(scale,scale);
    const selected = brush?.name === g.name, log = $('scale').value === 'log';
    const transform = log ? Math.log1p : v => v;
    const ceiling = transform(Math.max(1, metrics.n));
    const height = h-23, step = (w-2)/g.count;
    const tint = {r:'#ff9190',g:'#94dfab',b:'#97bfff'}[g.select.value] || g.color;
    g.panel.classList.toggle('active',selected);
    c.fillStyle = '#28313d';
    for (let i = 0; i <= 3; i++) c.fillRect(0,Math.round(4+i*height/3),w,1);
    if (selected) {
        c.fillStyle = '#76fbe331';
        c.fillRect(1+step*brush.low,3,step*(brush.high-brush.low+1),height+1);
    }
    for (let i = 0; i < g.count; i++) {
        if (!g.bins[i]) continue;
        const v = Math.max(0.6,height*transform(g.bins[i])/ceiling);
        c.fillStyle = selected && i >= brush.low && i <= brush.high ? '#fff5a6' : tint;
        const inset = g.count <= 16 ? step*.12 : 0;
        c.fillRect(1+i*step+inset,4+height-v,step-2*inset,v);
    }
    c.fillStyle = '#afbdcf';
    c.font = '11px Consolas, monospace';
    const ticks = g.count <= 8 ? Array.from({length:g.count},(_,i)=>i) :
        [0,1,2,3,4].map(i=>Math.min(g.count-1,Math.round(i*g.count/4)));
    for (const i of ticks) {
        c.textAlign = step>24 ? 'center' : i === 0 ? 'left' : i === g.count-1 ? 'right' : 'center';
        const label = g.name==='before' && metrics.fp && i ? Math.floor(-16+(i-2)*32/254)+'EV' : i;
        c.fillText(label,1+(i+.5)*step,h-4);
    }
}

function refreshPlots() {
    if (analysis.hidden || !metrics) return;
    $('moments').replaceChildren();
    for (const g of Object.values(graphs)) {
        g.bins = metrics[g.name][g.select.value];
        const d = distribution(g.bins);
        g.count = g.name === 'error' ? Math.max(4,2**Math.ceil(Math.log2(1+(d?.max||0)))) : 256;
        if (brush?.name === 'error') g.count = Math.max(g.count,2**Math.ceil(Math.log2(brush.high+1)));
        describe(g);
        paintGraph(g);
        const row = $('moments').insertRow();
        const title = document.createElement('th');
        title.textContent = g.label+' · '+g.select.selectedOptions[0].text +
            (g.name === 'before' && metrics.fp ? ' (indices)' : '');
        row.append(title);
        for (const key of ['min','mean','median','p95','p99','p999','max']) {
            row.insertCell().textContent = d ? fmt(d[key], key==='mean' ? 4 : 0) : '—';
        }
    }
    paintMask();
}

// This companion view always uses the full frame. Its scale is shared across
// the capture set, regardless of the current brush and spatial filters.
function showSeries(m) {
    const host = $('series');
    const fixed = m.pose === 'home';
    const siblings = manifest.filter(v => v.scene === m.scene && v.samples === m.samples &&
        (v.pose === 'home') === fixed && v.planes.before.vkFormat !== 97);
    host.replaceChildren();
    host.hidden = siblings.length < 2 || m.planes.before.vkFormat === 97;
    if (host.hidden) return;
    const heading = document.createElement('div');
    const label = document.createElement('strong');
    label.textContent = 'À 255 · image entière';
    const metric = document.createElement('span');
    const [a,b] = siblings;
    const change = a.clipped ? 100*(b.clipped-a.clipped)/a.clipped : null;
    metric.textContent = fixed ? (change === null ? 'Bloom' :
        'Bloom '+(change > 0 ? '+' : '')+fmt(change,1)+' %') : 'Orbite sans bloom';
    heading.append(label,metric);
    host.append(heading);
    const limit = Math.max(1,...manifest.map(v=>v.clipped));
    for (const item of siblings) {
        const row = document.createElement('div');
        const bar = document.createElement('span');
        const fill = document.createElement('i');
        const number = document.createElement('span');
        if (item === m) row.className = 'selected';
        number.textContent = fmt(item.clipped);
        fill.style.width = item.clipped/limit*100+'%';
        bar.append(fill);
        row.append(fixed ? (item.bloom ? 'Avec bloom' : 'Sans bloom') : item.azimuthDegrees+'°',bar,number);
        host.append(row);
    }
}

function updateAnalysis() {
    if (!current || analysis.hidden) return;
    const {m, planes} = current;
    selection = ($('obj').checked ? OBJECT : 0) | ($('edges').checked ? EDGE : 0) | ($('bg').checked ? BACKGROUND : 0);
    metrics = measure(m,planes,area,selection);
    showSeries(m);
    const {before:a, after:b, full, white, rmse, mae, n, fp} = metrics;
    $('totalCount').textContent = fmt(n)+' px';
    $('resetArea').disabled = !area;
    $('areaLabel').textContent = area ? 'X '+area.x0+'–'+area.x1+' · Y '+area.y0+'–'+area.y1+
        ' · '+(area.x1-area.x0+1)+' × '+(area.y1-area.y0+1) : 'Image entière';
    $('limit').disabled = fp;
    const figures = $('figures');
    figures.replaceChildren();
    function add(text, value, style='') {
        const el = document.createElement('span');
        const strong = document.createElement('strong');
        strong.className = style;
        strong.textContent = value;
        el.append(text, strong);
        figures.append(el);
    }
    if (!fp) {
        add('À 255',fmt(a.max[255]));
        add('R',fmt(a.r[255]),'red');
        add('V',fmt(a.g[255]),'green');
        add('B',fmt(a.b[255]),'blue');
        add('Les trois',fmt(full));
    }
    if (!fp) add('Noir en entrée',fmt(a.max[0]));
    add('Sortie à 255',fmt(b.max[255]));
    add('Noir en sortie',fmt(b.max[0]));
    add('Blanc en sortie',fmt(white));
    add('MAE',n ? fmt(mae,4) : '—');
    add('RMSE',n ? fmt(rmse,4) : '—');
    const levels = document.createElement('span');
    levels.id = 'simLevels';
    figures.append(levels);
    updateEVGraph();
}

function updateEVGraph() {
    if (!metrics || !current || analysis.hidden) return;
    const {m,planes} = current;
    const {bins,white} = simulationStats(m,planes,planes.simulated,area,selection);
    metrics.simulated = bins;
    const g = graphs.simulated;
    g.label = 'Sim. ' + evText();
    g.panel.querySelector('b').textContent = g.label;
    $('simLevels').textContent = 'Simulation · à 255 ' + fmt(bins.max[255]) + ' · blanc ' + fmt(white);
    refreshPlots();
}

function renderMask() {
    if (!current || analysis.hidden) return;
    const {width:w,height:h} = canvas;
    if (!$('mask').hidden) {
        maskContext.clearRect(0,0,w,h);
        maskContext.imageSmoothingEnabled = false;
        maskContext.drawImage(overlay,-sx*zoom,-sy*zoom,w*zoom,h*zoom);
    }
    $('box').hidden = !area;
    if (area) {
        const style = $('box').style;
        style.left = (area.x0-sx)*zoom*100/w+'%';
        style.top = (area.y0-sy)*zoom*100/h+'%';
        style.width = (area.x1-area.x0+1)*zoom*100/w+'%';
        style.height = (area.y1-area.y0+1)*zoom*100/h+'%';
    }
}

function paintMask() {
    if (analysis.hidden || !current) return;
    const {planes,m} = current;
    const {width:w,height:h} = m;
    $('clearBand').disabled = !brush;
    $('highlightCount').style.color = '#ffe080';
    $('mask').hidden = !brush && selection === ALL;
    let hits = 0;
    if (!$('mask').hidden) {
        if (overlay.width !== w || overlay.height !== h) {
            overlay.width = $('mask').width = w;
            overlay.height = $('mask').height = h;
        }
        const pixels = overlayContext.createImageData(w,h);
        const rgba = pixels.data;
        const bounds = area || {x0:0,x1:w-1,y0:0,y1:h-1};
        const channel = brush && graphs[brush.name].select.value;
        for (let j=bounds.y0; j<=bounds.y1; j++) {
            for (let p=j*w+bounds.x0,end=j*w+bounds.x1;p<=end;p++) {
                if (!(selection & coverage(planes.background,3*p))) {
                    rgba[p*4+3] = 195;
                    continue;
                }
                if (!brush) continue;
                const bin = binAt(planes,brush.name,channel,p);
                if (bin < brush.low || bin > brush.high) {
                    rgba[p*4+3] = 120;
                    continue;
                }
                hits++;
                rgba[p*4] = 255;
                rgba[p*4+1] = 216;
                rgba[p*4+2] = 64;
                rgba[p*4+3] = 192;
            }
        }
        overlayContext.putImageData(pixels,0,0);
    }
    $('highlightCount').textContent = brush ? fmt(hits)+' px'+
        (metrics.n ? ' · '+fmt(hits*100/metrics.n,2)+' %' : '') : '';
    renderMask();
}

function markRange(name,a,b) {
    if (!metrics) return;
    const low = clamp(Math.round(Math.min(a,b)),0,255), high = clamp(Math.round(Math.max(a,b)),0,255);
    brush = {name,low,high};
    $('plane').value = name;
    $('low').value = low;
    $('high').value = high;
    // Coalesce fast pointer moves into one pass over the image per repaint.
    if (painting) return;
    painting = true;
    requestAnimationFrame(() => { painting = false; refreshPlots(); });
}
$('mark').onclick = () => markRange($('plane').value,Number($('low').value),Number($('high').value));
$('limit').onclick = () => {
    graphs.before.select.value = 'max';
    markRange('before',255,255);
};
$('clearBand').onclick = () => { brush = null; refreshPlots(); };
for (const key of ['obj','edges','bg']) $(key).onchange = updateAnalysis;
$('scale').onchange = refreshPlots;
function setTrace(flag) {
    stage.classList.toggle('tracing',flag);
    press('trace',flag);
    $('trace').textContent = flag ? 'Annuler le tracé' : 'Tracer une zone';
}
$('trace').onclick = () => {
    stop();
    setTrace(!stage.classList.contains('tracing'));
    if (stage.classList.contains('tracing')) stage.scrollIntoView({block:'nearest'});
};
$('resetArea').onclick = () => { area = null; setTrace(false); updateAnalysis(); };
$('histograms').onclick = () => {
    analysis.hidden = !analysis.hidden;
    press('histograms',!analysis.hidden);
    $('histograms').setAttribute('aria-expanded',!analysis.hidden);
    document.body.classList.toggle('analyzing',!analysis.hidden);
    if (analysis.hidden) {
        setTrace(false);
        $('box').hidden = $('mask').hidden = true;
    } else updateAnalysis();
};
new ResizeObserver(() => {
    if (!analysis.hidden && metrics) for (const g of Object.values(graphs)) paintGraph(g);
}).observe($('plots'));

function nativePoint(e) {
    const [u,v] = coordinates(e);
    return [sx + u*canvas.width/zoom,sy + v*canvas.height/zoom];
}

function zoneEvent(e) {
    if (analysis.hidden || !current) return;
    if (e.type === 'pointerdown') {
        if (e.button !== 0 || drag || tracing || !(stage.classList.contains('tracing') || e.shiftKey)) return;
        stop();
        tracing = {id:e.pointerId, from:nativePoint(e), original:area};
        stage.setPointerCapture(e.pointerId);
    }
    if (!tracing || tracing.id !== e.pointerId) return;
    e.stopImmediatePropagation();
    if (e.type === 'pointercancel' || e.type === 'lostpointercapture') {
        area = tracing.original;
    } else area = region(tracing.from,nativePoint(e),canvas.width,canvas.height);
    if (e.type === 'pointerdown' || e.type === 'pointermove') {
        $('mask').hidden = true;
        renderMask();
    } else {
        tracing = null;
        setTrace(false);
        updateAnalysis();
    }
}
for (const kind of ['pointerdown','pointermove','pointerup','pointercancel','lostpointercapture']) {
    stage.addEventListener(kind,zoneEvent,true);
}
