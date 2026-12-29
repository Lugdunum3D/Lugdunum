// Keep analysis local to the overview. The existing probe owns selection
// and persistence across sample changes, CPU simulation and A/B comparisons.
function setupChartMetrics(names, select, preview) {
    const keys = Object.keys(names);
    const steps = {input:'Entrée', stored:'Stockage', exposed:'Gain ×4,5',
                   mapped:'Uncharted 2', encoded:'Gamma 2,2', sdr:'Code SDR'};
    const explanations = {
        quantized:'Entrées de 0 à 1 modifiées par l’arrondi UNORM8',
        clipped:'Entrées supérieures à 1 ramenées à 1 par le stockage UNORM8',
        white:'Sorties HDR idéales à 255 après conversion SDR, quelle que soit la valeur stockée',
        mismatch:'Différence entre Vulkan et Legacy en intensité linéaire ou en sortie SDR'
    };
    const note = () => stage === 'before'
        ? 'Aperçu 0–8, gamma 2,2 · Survolez une barre ou un diagnostic pour repérer les plages.'
        : 'Histogrammes par groupes de 4 codes · Survolez pour repérer les plages, cliquez pour les parcourir.';
    let enabled = true, component = 'max', patches, stage, analysis, currentIndex;
    const channelName = () => component === 'max' ? 'Max RVB' : ['Rouge','Vert','Bleu'][component];
    const extent = bin => stage === 'after' ? (4*bin)+'–'+(4*bin+3) :
        '['+numeric(bin/8)+' ; '+numeric((bin+1)/8)+(bin === 63 ? ']' : '[');

    function highlight(ids, label) {
        const chosen = new Set(ids);
        for (const tile of $('boards').querySelectorAll('[data-patch]')) {
            tile.classList.toggle('matched',chosen.has(Number(tile.dataset.patch)));
        }
        for (const key of keys) {
            const hits = new Set(ids.map(i => analysis.rows[i][key].bucket));
            for (const bar of $(key+'Bars').children) {
                bar.classList.toggle('matched',hits.has(Number(bar.dataset.bin)));
            }
        }
        $('metricHint').textContent = label || note();
    }

    function link(button, ids, label) {
        const message = label+' · '+ids.length+(ids.length === 1 ? ' plage' : ' plages');
        button.setAttribute('aria-label',message);
        button.onpointerenter = button.onfocus = () => highlight(ids,message);
        button.onpointerleave = button.onblur = () => highlight([]);
        button.onclick = () => {
            if (!ids.length) return;
            select(ids[(ids.indexOf(currentIndex)+1) % ids.length],true);
            highlight(ids,message);
        };
    }

    function histogram(key) {
        const bars = $(key+'Bars');
        bars.replaceChildren();
        bars.dataset.peak = analysis.peak;
        const entries = [...analysis.bins[key]].sort(([a],[b]) => a-b);
        // Expand hit areas into empty space without displacing small bars.
        for (const [j,[bin,ids]] of entries.entries()) {
            const bar = document.createElement('button');
            const x = bin+0.5;
            const left = Math.min(3,(bin-(entries[j-1]?.[0] ?? -1))/2);
            const right = Math.min(3,((entries[j+1]?.[0] ?? 64)-bin)/2);
            bar.style.left = 100*(x-left)/64+'%';
            bar.style.width = 100*(left+right)/64+'%';
            bar.style.setProperty('--center',100*left/(left+right)+'%');
            bar.style.setProperty('--height',100*ids.length/analysis.peak+'%');
            bar.dataset.bin = bin;
            bar.dataset.count = ids.length;
            link(bar,ids,names[key]+' · '+channelName()+' · '+extent(bin));
            bars.append(bar);
        }
        const ticks = bars.nextElementSibling.children;
        ticks[1].textContent = stage === 'after' ? 128 : 4;
        ticks[2].textContent = stage === 'after' ? 255 : 8;
    }

    function response() {
        const points = $('responsePoints');
        points.replaceChildren();
        for (const [i,p] of patches.entries()) {
            if (!p.input.every(v => v === p.input[0])) continue;
            const button = document.createElement('button');
            button.style.left = 100*p.input[0]/8+'%';
            button.style.bottom = 100*p.vulkan.after[0]/255+'%';
            button.dataset.point = i;
            button.setAttribute('aria-label','Gris '+numeric(p.input[0])+' · Vulkan '+p.vulkan.after[0]);
            button.onpointerenter = e => { if (e.pointerType !== 'touch') preview(i); };
            button.onpointerleave = () => preview(null);
            button.onclick = () => select(i,true);
            points.append(button);
        }
    }

    function draw() {
        analysis = chartAnalysis(patches,component,stage);
        for (const button of $('metricControls').querySelectorAll('button')) {
            button.setAttribute('aria-pressed',String(button.dataset.channel === String(component)));
        }
        for (const key of keys) histogram(key);
        for (const button of $('losses').children) {
            const k = button.dataset.loss;
            const ids = analysis.losses[k];
            button.querySelector('b').textContent = ids.length+' / 16';
            link(button,ids,explanations[k]+' · '+channelName());
        }
        response();
        highlight([]);
    }

    function probe(i) {
        if (!analysis) return;
        currentIndex = i;
        const row = analysis.rows[i];
        const {legacy, vulkan, ideal} = row;
        for (const key of keys) {
            const bin = row[key].bucket;
            const count = analysis.bins[key].get(bin).length;
            $(key+'Range').textContent = extent(bin)+' · '+count+(count === 1 ? ' plage' : ' plages');
            for (const bar of $(key+'Bars').children) {
                bar.classList.toggle('inBucket',Number(bar.dataset.bin) === bin);
            }
        }
        for (const button of $('losses').children) {
            button.classList.toggle('affected',analysis.losses[button.dataset.loss].includes(i));
        }
        $('traceHeading').textContent = 'Plage '+(i+1)+' · '+channelName();
        $('traceSummary').textContent = 'Vulkan − Legacy · intensité '+numeric(row.storageError)+' · codes SDR '+row.outputError;
        for (const tr of $('traceBody').rows) {
            const step = tr.dataset.step;
            tr.classList.toggle('inspected',step === (stage === 'after' ? 'sdr' : 'stored'));
            keys.forEach((key,col) => {
                const value = row[key][step];
                const cell = tr.cells[col+1];
                cell.textContent = value === null ? '—' : numeric(value);
                cell.title = value === null ? 'Étape GPU non capturée' : String(value);
            });
        }
        $('responseCursor').style.left = 100*legacy.input/8+'%';
        for (const dot of $('responsePoints').children) {
            dot.classList.toggle('observed',Number(dot.dataset.point) === i);
        }
        $('responseValue').textContent = numeric(legacy.input)+' → '+legacy.sdr+' / '+vulkan.sdr+' / '+ideal.sdr;
    }

    function update(data, plane, overview) {
        const show = enabled && overview;
        $('toggleMetrics').hidden = !overview;
        $('toggleMetrics').setAttribute('aria-expanded',String(show));
        press('toggleMetrics',show);
        $('metrics').hidden = $('metricControls').hidden = !show;
        $('chartCompare').classList.toggle('expanded',show);
        patches = data;
        stage = plane;
        analysis = null;
        if (show && data) draw();
    }

    for (const key of keys) {
        const box = document.createElement('div');
        box.className = 'miniHist';
        box.innerHTML = '<small></small><div class="bars" role="group"></div>' +
            '<div class="barTicks"><span>0</span><span></span><span></span></div>';
        box.firstElementChild.id = key+'Range';
        const bars = box.querySelector('.bars');
        bars.id = key+'Bars';
        bars.setAttribute('aria-label','Histogramme · '+names[key]);
        $(key+'Grid').after(box);
    }
    for (const [step,label] of Object.entries(steps)) {
        const row = $('traceBody').insertRow();
        row.dataset.step = step;
        const th = document.createElement('th');
        th.textContent = label;
        row.append(th);
        for (const key of keys) row.insertCell();
    }
    const samples = chartResponse();
    for (const key of ['legacy','ideal']) {
        $(key+'Line').setAttribute('d',samples.map((v,i) => (i ? 'L' : 'M')+i+' '+(255-v[key])).join(''));
    }
    for (const value of [0,64,128,192,224,255]) {
        const line = document.createElement('span');
        line.className = 'yTick';
        line.style.bottom = 100*value/255+'%';
        line.dataset.label = value;
        $('transfer').prepend(line);
    }
    for (const value of [0,1,2,4,6,8]) {
        const tick = document.createElement('span');
        tick.className = 'xTick';
        tick.style.left = 100*value/8+'%';
        tick.textContent = value;
        $('transfer').append(tick);
    }
    $('toggleMetrics').onclick = () => {
        enabled = !enabled;
        update(patches,stage,true);
        probe(patchIndex);
    };
    for (const button of $('metricControls').querySelectorAll('button')) {
        button.onclick = () => {
            const value = button.dataset.channel;
            component = value === 'max' ? value : Number(value);
            if (analysis) { draw(); probe(currentIndex); }
        };
    }
    return {probe,update};
}
