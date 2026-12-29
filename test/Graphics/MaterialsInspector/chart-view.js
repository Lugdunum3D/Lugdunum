// Compare the two 1280 × 720 charts. Keep only their 16 center readings.
// The 962-wide captures are for testing fractional boundaries.
function setupChartView() {
    const names = {legacy:'CPU Legacy', vulkan:'Vulkan mesuré', ideal:'HDR idéal'};
    $('comparisonGuide').hidden = $('comparisonKeys').hidden = !chartManifest.length;
    $('metricsGuide').hidden = $('lossGuide').hidden = !chartManifest.length;
    let metrics;
    const cache = new Map();
    const edges = chartManifest.length ? setupResolveView() : null;
    let view = edges ? (location.hash === '#msaa' ? 'boundaries' : 'overview') : 'cpu';
    let plane = 'after', aa = 1;
    let data, pinned = false, hover = null, request = 0;
    const active = () => lab && (view === 'overview' || view === 'pair');
    const pair = () => $('chartPair').value.split('-');
    const values = rgb => rgb.map(numeric).join(' · ');
    const color = source => 'rgb(' + chartPreview(source,plane).join(',') + ')';

    function probeChart() {
        if (!data) return;
        const index = hover ?? patchIndex, p = data[index];
        const unit = plane === 'after' ? 'RVB · SDR' : 'RVB · linéaire';
        $('holdPatch').setAttribute('aria-label', pinned ? 'Libérer la plage' : 'Figer la plage');
        $('probeIndex').textContent = 'Plage ' + (index+1) + ' / ' + data.length;
        $('probeInput').textContent = values(p.input);
        $('probePixel').textContent = 'Pixel (' + p.x + ', ' + p.y + ')';
        $('holdPatch').querySelector('span').textContent = pinned ? 'Figée' : 'Suivi';
        press('holdPatch', pinned);
        for (const i of keyPatches) press('level'+i, i === index);
        for (const tile of $('chartContent').querySelectorAll('[data-patch]')) {
            tile.setAttribute('aria-pressed', String(Number(tile.dataset.patch) === index));
        }
        metrics.probe(index);
        if (view === 'pair') {
            const [a,b] = pair();
            for (const [id,key] of [['a',a],['b',b]]) {
                readout(id+'Reading', names[key] + ' · ' + unit, p[key][plane], key);
            }
            readout('diffReading', 'Écart absolu par canal',
                p[a][plane].map((v,c) => Math.abs(v - p[b][plane][c])));
        } else {
            for (const key of Object.keys(names)) readout(key+'Reading', unit, p[key][plane], key);
        }
    }

    function readout(id, label, rgb, source = '') {
        const row = $(id);
        row.dataset.source = source;
        row.className = 'reading';
        row.firstElementChild.textContent = label;
        row.lastElementChild.textContent = values(rgb);
    }

    function select(index, lock) {
        patchIndex = index;
        hover = null;
        pinned = lock;
        probeChart();
    }

    function preview(index) {
        if (pinned || hover === index) return;
        hover = index;
        probeChart();
    }

    function makeGrid(grid, wipe) {
        grid.onpointerleave = () => preview(null);
        for (let i=0; i<chartInputs.length; i++) {
            const tile = document.createElement('button');
            tile.dataset.patch = i;
            grid.append(tile);
            let start, moved = false;
            tile.onpointerenter = e => {
                if (e.pointerType !== 'touch') preview(i);
            };
            tile.onclick = e => {
                if (moved && e.detail) return;
                select(i, !pinned || patchIndex !== i);
            };
            if (!wipe) continue;
            tile.onpointerdown = e => {
                if (!e.isPrimary || e.button !== 0) return;
                moved = false;
                start = e.clientX;
                tile.setPointerCapture(e.pointerId);
            };
            tile.onpointermove = e => {
                if (!e.isPrimary || !tile.hasPointerCapture(e.pointerId)) return;
                if (!moved && Math.abs(e.clientX-start) < 3) return;
                moved = true;
                const r = tile.getBoundingClientRect();
                $('chartSplit').value = 100*(e.clientX-r.left)/r.width;
                setSplit();
            };
        }
    }

    function setSplit() {
        const percent = $('chartSplit').valueAsNumber;
        const [a,b] = pair();
        $('splitGrid').style.setProperty('--part',percent+'%');
        $('splitGrid').classList.toggle('solo',percent === 0 || percent === 100);
        $('aName').textContent = names[a] + ' · ' + percent + ' %';
        $('bName').textContent = names[b] + ' · ' + (100-percent) + ' %';
        $('aName').dataset.source = a;
        $('bName').dataset.source = b;
        $('chartSplit').setAttribute('aria-valuetext', $('aName').textContent + ', ' + $('bName').textContent);
    }

    function paintGrid(grid, left, right) {
        for (const [i,p] of data.entries()) {
            const tile = grid.children[i];
            const label = key => names[key] + ' ' + values(p[key][plane]);
            tile.style.backgroundColor = color(p[left]);
            if (right) tile.style.setProperty('--right',color(p[right]));
            tile.setAttribute('aria-label','Plage '+(i+1)+' · entrée '+values(p.input)+' · '+
                label(left)+(right ? ' · '+label(right) : ''));
        }
    }

    function paint() {
        metrics.update(data,plane,view === 'overview');
        $('boards').hidden = view !== 'overview';
        $('pairView').hidden = view !== 'pair';
        const cpuPair = view === 'pair' && !pair().includes('vulkan');
        $('chartAA').hidden = $('chartOrigin').hidden = $('probePixel').hidden = cpuPair;
        press('showSDR',plane === 'after');
        press('showStored',plane === 'before');
        $('chartScale').textContent = plane === 'after'
            ? '0 EV · Uncharted 2 · gain ×4,5 · gamma 2,2 · SDR 0–255'
            : '0 EV · valeurs linéaires · aperçu commun de 0 à 8, gamma 2,2';
        if (!data) return;
        if (view === 'pair') {
            setSplit();
            paintGrid($('splitGrid'), ...pair());
        } else {
            for (const key of Object.keys(names)) paintGrid($(key+'Grid'),key);
        }
        probeChart();
    }

    async function loadChart() {
        const ticket = ++request;
        const index = chartIndex(chartManifest,centerExtent,aa);
        data = null;
        $('chartContent').hidden = true;
        $('chartStatus').hidden = false;
        $('chartStatus').textContent = 'Lecture de la mire Vulkan…';
        press('noAA',aa === 1);
        press('msaa4',aa === 4);
        paint();
        try {
            if (!cache.has(index)) {
                cache.set(index, decodeChart(index).then(frame =>
                    chartComparison(frame, chartAt(exposureModel(0,frame.m.toneMapping)))));
            }
            const result = await cache.get(index);
            if (ticket !== request) return;
            const m = chartManifest[index];
            const hex = n => n.toString(16).toUpperCase().padStart(4,'0');
            const format = v => v === 97 ? 'RGBA16F' : v === 44 ? 'BGRA8' : 'RGBA8';
            $('gpuFormat').textContent = format(m.planes.before.vkFormat) + ' → ' + format(m.planes.after.vkFormat);
            $('chartOrigin').title = m.key + ' · pilote ' + m.gpu.driverVersion;
            $('chartContent').dataset.capture = m.key;
            $('chartOrigin').textContent = 'GPU ' + hex(m.gpu.vendorId) + ':' + hex(m.gpu.deviceId) +
                ' · ' + m.width + ' × ' + m.height + ' · ' + (m.samples === 1 ? 'sans MSAA' : 'MSAA 4×') +
                ' · image ' + m.frame;
            data = result;
            paint();
            $('chartStatus').hidden = true;
            $('chartContent').hidden = false;
        } catch (error) {
            cache.delete(index);
            if (ticket === request) $('chartStatus').textContent = 'Mire Vulkan indisponible. ' + error.message;
        }
    }

    function sync() {
        hover = null;
        $('chartViews').hidden = !lab || !chartManifest.length;
        for (const button of $('chartViews').children) press(button.id,button.id === view);
        const inspecting = lab && view === 'boundaries';
        $('chartScene').hidden = $('labHint').hidden = !lab || view !== 'cpu';
        $('chartCompare').hidden = !active();
        $('evBar').hidden = active() || inspecting;
        edges?.(inspecting);
        if (active()) loadChart();
        else {
            request++;
            if (!inspecting) refreshEV(!lab && Number($('ev').value)!==0);
        }
    }

    if (!chartManifest.length) return sync;
    for (const [key,desc] of [['legacy','UNORM8'],['vulkan',''],['ideal','Double précision']]) {
        const board = document.createElement('section');
        board.className = 'chartCard';
        board.dataset.source = key;
        board.innerHTML = '<div class="boardTitle"><h2></h2><small></small></div>' +
            '<div class="swatches"></div><div><small></small><b></b></div>';
        board.querySelector('h2').textContent = names[key];
        board.querySelector('small').textContent = desc;
        if (key === 'vulkan') board.querySelector('small').id = 'gpuFormat';
        const grid = board.querySelector('.swatches');
        grid.id = key+'Grid';
        board.lastElementChild.id = key+'Reading';
        $('boards').append(board);
        makeGrid(grid,false);
    }
    metrics = setupChartMetrics(names,select,preview);
    makeGrid($('splitGrid'),true);
    for (const i of keyPatches) {
        choice('quickLevels','level'+i,String(chartInputs[i][0]),() => select(i,true));
    }
    for (const button of $('chartViews').children) button.onclick = () => { view = button.id; sync(); };
    $('chartPair').onchange = paint;
    $('chartSplit').oninput = setSplit;
    $('holdPatch').onclick = () => select(patchIndex,!pinned);
    $('noAA').onclick = () => { aa = 1; loadChart(); };
    $('msaa4').onclick = () => { aa = 4; loadChart(); };
    $('showStored').onclick = () => { plane = 'before'; paint(); };
    $('showSDR').onclick = () => { plane = 'after'; paint(); };
    document.addEventListener('keydown', e => {
        if (!active() || !data || e.ctrlKey || e.metaKey || e.altKey || $('guide').open) return;
        const i = hover ?? patchIndex;
        if (e.key === 'Escape') select(patchIndex,false);
        else if (e.target.matches('input,select')) return;
        else if (arrows[e.key]) {
            const [dx,dy] = arrows[e.key];
            const next = clamp(Math.floor(i/chartSide)+dy,0,chartSide-1)*chartSide +
                clamp(i%chartSide+dx,0,chartSide-1);
            select(next,true);
            if (e.target.hasAttribute('data-patch')) e.target.parentElement.children[next].focus();
        } else {
            // The physical number row also works on AZERTY without Shift.
            const level = Number(e.code?.match(/^Digit([1248])$/)?.[1] ?? e.key);
            const index = keyPatches.find(k => chartInputs[k][0] === level);
            if (index === undefined) return;
            select(index,true);
        }
        e.preventDefault();
    });
    return sync;
}
