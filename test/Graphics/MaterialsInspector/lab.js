let lab = false, ev = 0, frameRequest = 0;
let patchIndex = 9, channel = 0, patches, wipeDrag;
const keyPatches = [4,7,9,10];
const variants = ['legacy','ideal'];
const evText = () => (ev>0 ? '+' : '') + fmt(ev,1) + ' EV';
const numeric = v => v.toLocaleString('fr-FR',{maximumSignificantDigits:5});
const codes = channels => channels.map(c => c.sdr);
const rgbText = rgb => rgb.every(c => c === rgb[0]) ? String(rgb[0]) : rgb.join(' ');

function pixelSteps() {
    if (!current || !$('pixelSteps').open) return;
    const model=exposureModel(ev,current.m.toneMapping);
    const {before,background}=current.planes;
    const index=3*(y*current.m.width+x);
    const channels=[0,1,2].map(c=>{
        const i=index+c;
        const value=before instanceof Uint8Array ? before[i]/255 : before[i];
        return channelAt(value,model,false,background[i]/255);
    });
    const body=$('pixelRows');
    if (!body.rows.length) {
        for (const label of ['Stockage','Après gain','Courbe','Gamma','Fond','Code SDR']) {
            const row=body.insertRow();
            const th=document.createElement('th');
            th.textContent=label;
            row.append(th);
            for (let i=0;i<3;i++) row.insertCell();
        }
    }
    const keys=['stored','exposed','mapped','encoded','background','sdr'];
    keys.forEach((key,r)=>channels.forEach((v,i)=>{
        const value=key === 'background' ? background[index+i]/255 : v[key];
        const cell=body.rows[r].cells[i+1];
        cell.textContent=key === 'sdr' ? String(value) : fmt(value,3);
        cell.title=String(value);
    }));
}

function recomputeEV() {
    // Only the additional plane is replaced. Keep the five original planes intact.
    current.planes.simulated = simulate(current.planes, exposureModel(ev,current.m.toneMapping));
    textures.delete('simulated');
}

function selectEVPair() {
    if (split === 0 || split === 1) split = .5;
    sources('after','simulated');
}

function refreshEV(autoPair) {
    cancelAnimationFrame(frameRequest);
    ev = Number($('ev').value);
    $('evValue').textContent = evText();
    $('ev').setAttribute('aria-valuetext',evText());
    const model = exposureModel(ev,lab ? standardCurve : current?.m.toneMapping);
    $('effective').textContent = 'Gain × ' + numeric(model.gain);
    for (const button of $('evPresets').children) press(button.id, Number(button.value) === ev);
    if (lab) {
        patches = chartAt(model);
        paintChart();
    } else if (current) {
        recomputeEV();
        if (autoPair && ![$('left').value,$('right').value].includes('simulated')) selectEVPair();
        else sources();
        updateEVGraph();
        probe();
    }
}

function showLab(active) {
    if (active === lab) return;
    stop();
    lab = active;
    document.body.classList.toggle('lab',lab);
    $('chartScene').hidden = $('labHint').hidden = !lab;
    press('chart',lab);
    press('iron',!lab && scene === 'iron');
    press('grid',!lab && scene === 'grid');
    refreshEV(!lab && Number($('ev').value)!==0);
}

function selectPatch(index) {
    patchIndex = index;
    const patch = patches[index];
    const input = patch.input.map(numeric).join(' · ');
    $('patchTitle').textContent = 'Plage ' + (index+1) + ' / 16';
    $('original').textContent = input;
    for (let i=0;i<patches.length;i++) press('patch'+i,i===index);
    for (const i of keyPatches) press('jump'+i,i===index);
    for (let i=0;i<3;i++) press('ch'+i,i===channel);
    const body = $('stepRows');
    body.replaceChildren();
    for (const [key,label] of Object.entries({stored:'Stockage',exposed:'Après gain',mapped:'Uncharted 2',
                                             encoded:'Gamma 2,2',sdr:'Code SDR'})) {
        const row=body.insertRow();
        const th=document.createElement('th');
        th.textContent=label;
        row.append(th);
        for (const path of variants) {
            const value = patch[path][channel][key];
            const cell = row.insertCell();
            cell.textContent = numeric(value);
            cell.title = String(value);
        }
    }
}

function drawPatchHistogram(path) {
    if (!lab || !patches) return;
    const bins = new Uint8Array(256);
    for (const patch of patches) bins[Math.max(...codes(patch[path]))]++;
    const graph = $(path+'Bins');
    const w=graph.clientWidth, h=graph.clientHeight, scale=Math.max(2,devicePixelRatio);
    if (!w || !h) return;
    graph.width = Math.round(scale*w);
    graph.height = Math.round(scale*h);
    const c=graph.getContext('2d');
    c.scale(scale,scale);
    c.fillStyle='#313b48';
    c.fillRect(3,h-18,w-6,1);
    c.font='11px Consolas,monospace';
    const pos = i => 4 + (w-8)*i/255;
    const points=[];
    for (let i=0;i<256;i++) {
        if (!bins[i]) continue;
        const bar=(h-23)*bins[i]/16;
        c.fillStyle=path==='legacy' ? '#77e3c5' : '#ffb88d';
        c.fillRect(pos(i)-2,h-18-bar,4,bar);
        points.push(i+' × '+bins[i]);
    }
    c.fillStyle='#a8b4c3';
    for (const i of [0,128,255]) {
        c.textAlign = i===0 ? 'left' : i===255 ? 'right' : 'center';
        c.fillText(i,pos(i),h-3);
    }
    graph.title=points.join(' · ');
    graph.setAttribute('aria-label',graph.title);
    $(path+'White').textContent = bins[255]+' / 16 à 255';
}

function paintChart() {
    for (const [index,patch] of patches.entries()) {
        const tile = $('patch'+index);
        const a=codes(patch.legacy), b=codes(patch.ideal);
        tile.style.setProperty('--a','rgb('+a.join(',')+')');
        tile.style.setProperty('--b','rgb('+b.join(',')+')');
        tile.querySelector('small').firstChild.textContent=rgbText(a);
        tile.querySelector('small').lastChild.textContent=rgbText(b);
        tile.setAttribute('aria-label','Plage '+(index+1)+' · '+tile.firstChild.textContent+
            ' · UNORM8 '+a.join(' ')+' · HDR idéal '+b.join(' '));
        if (keyPatches.includes(index)) {
            const values=$('jump'+index).querySelector('div');
            values.firstChild.textContent=a[0];
            values.lastChild.textContent=b[0];
        }
    }
    selectPatch(patchIndex);
    variants.forEach(drawPatchHistogram);
}

function setPatchSplit(value) {
    $('patchSplit').value = value;
    $('patches').style.setProperty('--split',$('patchSplit').value+'%');
    $('patchSplit').setAttribute('aria-valuetext',$('patchSplit').value+' % UNORM8');
}

function setupEV() {
    $('ev').oninput = () => {
        cancelAnimationFrame(frameRequest);
        frameRequest = requestAnimationFrame(() => refreshEV(true));
    };
    for (const value of [-2,-1,0,1,2]) {
        const id='preset'+(value+2);
        choice('evPresets',id,(value>0 ? '+' : '')+value,() => {
            $('ev').value = value;
            refreshEV(true);
        });
        $(id).value = value;
        $(id).title = value+' EV';
    }
    $('pixelSteps').ontoggle = pixelSteps;
    $('chart').onclick = () => showLab(true);
    $('pairEV').onclick = selectEVPair;
    $('patchSplit').oninput = () => setPatchSplit($('patchSplit').value);
    setPatchSplit(50);
    for (const [i,name] of ['Rouge','Vert','Bleu'].entries()) {
        choice('channel','ch'+i,name,() => { channel=i; selectPatch(patchIndex); });
    }
    for (const id of keyPatches) {
        choice('staircase','jump'+id,String(chartInputs[id][0]),() => selectPatch(id));
        $('jump'+id).insertAdjacentHTML('beforeend','<div><span></span><span></span></div>');
    }
    for (const [i,input] of chartInputs.entries()) {
        choice('patches','patch'+i,'',() => selectPatch(i));
        const tile=$('patch'+i);
        tile.className='patch';
        const title=document.createElement('b');
        title.textContent=rgbText(input.map(numeric));
        tile.append(title);
        tile.insertAdjacentHTML('beforeend','<small><span></span><span></span></small>');
        tile.onpointerdown=e=>{
            if (e.button !== 0 || wipeDrag) return;
            selectPatch(i);
            wipeDrag={id:e.pointerId,start:e.clientX};
            tile.setPointerCapture(e.pointerId);
        };
        tile.onpointermove=e=>{
            if (!wipeDrag || wipeDrag.id !== e.pointerId || Math.abs(e.clientX-wipeDrag.start)<3) return;
            const r=tile.getBoundingClientRect();
            setPatchSplit(clamp(Math.round(100*(e.clientX-r.left)/r.width),0,100));
        };
        tile.onlostpointercapture=() => { wipeDrag=null; };
    }
    for (const path of variants) {
        const row=document.createElement('div');
        row.className='binRow';
        const label=document.createElement('b');
        label.textContent=path==='legacy' ? 'UNORM8' : 'HDR idéal';
        const graph=document.createElement('canvas');
        graph.id=path+'Bins';
        graph.setAttribute('role','img');
        const count=document.createElement('small');
        count.id=path+'White';
        row.append(label,graph,count);
        $('chartBins').append(row);
    }
    new ResizeObserver(()=>variants.forEach(drawPatchHistogram)).observe($('chartBins'));
    refreshEV(false);
}
