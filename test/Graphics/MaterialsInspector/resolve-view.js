function setupResolveView() {
    const root = $('edgeInspector');
    $('edgeGuide').hidden = false;
    const model = exposureModel(0);
    const encode = v => channelAt(v,model).sdr;
    const names = {single:'Vulkan 1×', msaa:'Vulkan 4×', legacy:'CPU Legacy', ideal:'HDR idéal', late:'SDR puis mélange'};
    const colors = {single:'#cbd4de',msaa:'#90c2ff',legacy:'#77e3c5',ideal:'#ffb88d',late:'#d3a5ff'};
    const crops = [], hidden = new Set();
    const rgb = values => values.map(numeric).join(' · ');
    const caption = values => values.every(v => v === values[0]) ? numeric(values[0]) :
        ['Rouge','Vert','Bleu'].find((_,c) => values[c] === 1 && values.filter(Boolean).length === 1) ||
        '('+values.map(numeric).join(' / ')+')';
    const ink = v => 'rgb('+v.map(n => Math.round(255*Math.min(1,n))).join(',')+')';
    const curve = $('edgeGraph');
    let frames, boundaries, edge, loading, standard, graphBounds, hdr;
    let point, center, locked = false, zoom = 32, count = null, channelIndex = 1, phase = 'after';
    const sampleCount = x => leftSamples(edge.line,x,standard);
    const read = (source,x,y) => chartPixel(frames[source],x,y);
    const keys = Object.keys(names);

    function place(x,y,lock,recenter = false) {
        const origin = Math.floor(edge.line);
        // Keep both source patches in view without crossing another boundary.
        x = clamp(x,origin-64,origin+64);
        y = clamp(y,0,frames.msaa.m.height-1);
        const row = chartRow(y,frames.msaa.m.height);
        if (edge.row !== row) edge = boundaries.find(b => b.row === row && b.col === edge.col);
        $('edgeChoice').value = boundaries.indexOf(edge);
        point = {x,y};
        locked = lock;
        if (recenter || !center) {
            const w = Math.min(...crops.map(c => c.canvas.clientWidth));
            const r = Math.max(0,Math.floor((w/zoom-1)/2));
            center = {x:clamp(origin,x-r,x+r),y};
        }
        refresh();
    }

    function chooseEdge(index) {
        edge = boundaries[index];
        count = null;
        place(Math.floor(edge.line), edge.y, false, true);
    }

    // Display FP16 inputs on the same 0..8 scale as the chart. Keep native probe values.
    function drawCrop({canvas,field,source,stage}) {
        const w = canvas.width = canvas.clientWidth, h = canvas.height = canvas.clientHeight;
        if (!w || !h) return;
        const c = canvas.getContext('2d',{alpha:false});
        const x0 = Math.floor((w-zoom)/2), y0 = Math.floor((h-zoom)/2);
        const {width,height} = frames[source].m;
        const plane = frames[source].planes[stage];
        const code = plane instanceof Float32Array ? v => Math.round(255*Math.pow(v/8,1/2.2)) : v => v;
        c.fillStyle = '#10151b';
        c.fillRect(0,0,w,h);
        for (let py=y0%zoom-zoom; py<h; py+=zoom) {
            const y = center.y + (py-y0)/zoom;
            if (y<0 || y>=height) continue;
            for (let px=x0%zoom-zoom; px<w; px+=zoom) {
                const x = center.x + (px-x0)/zoom;
                const p = 3*(y*width+x);
                c.fillStyle = 'rgb('+code(plane[p])+','+code(plane[p+1])+','+code(plane[p+2])+')';
                c.fillRect(px,py,zoom,zoom);
                if ($('edgeGrid').checked) {
                    c.strokeStyle = 'rgba(12,16,23,.36)';
                    c.strokeRect(px+0.5,py+0.5,zoom,zoom);
                }
            }
        }
        const a = x0+(point.x-center.x)*zoom, b = y0+(point.y-center.y)*zoom;
        c.strokeStyle = '#10151b';
        c.lineWidth = 4;
        c.strokeRect(a,b,zoom,zoom);
        c.strokeStyle = '#fff';
        c.lineWidth = 2;
        c.strokeRect(a,b,zoom,zoom);
        field.textContent = rgb(read(source,point.x,point.y)[stage]);
        canvas.setAttribute('aria-label',names[source]+' · '+(stage === 'before' ? 'Avant' : 'Après')+
            ' · pixel '+point.x+', '+point.y+' · RVB '+field.textContent);
    }

    function cropPick(e,lock) {
        if (locked && !lock) return;
        const r = e.currentTarget.getBoundingClientRect();
        const offset = (pos,length) => Math.floor((pos-Math.floor((length-zoom)/2))/zoom);
        const x = center.x+offset(e.clientX-r.left,e.currentTarget.clientWidth);
        const y = center.y+offset(e.clientY-r.top,e.currentTarget.clientHeight);
        if (y<0 || y>=frames.msaa.m.height) return;
        if (!lock && point.x === x && point.y === y) return;
        place(x,y,lock && !(locked && point.x === x && point.y === y));
    }

    for (const stage of ['before','after']) {
        for (const source of ['single','msaa']) {
            const panel = document.createElement('div');
            panel.className = 'edgeCrop';
            panel.innerHTML = '<div><span></span><b></b></div><canvas role="img"></canvas>';
            panel.firstChild.firstChild.textContent = (source === 'single' ? '1×' : '4×') +
                (stage === 'before' ? ' · Avant' : ' · Après');
            const canvas = panel.lastChild;
            canvas.id = source+(stage === 'before' ? 'Raw' : 'Final');
            canvas.onpointermove = e => { if (e.pointerType !== 'touch') cropPick(e,false); };
            canvas.onclick = e => cropPick(e,true);
            $('edgeCrops').append(panel);
            crops.push({canvas,field:panel.firstChild.lastChild,stage,source});
        }
    }

    function diagram(n) {
        const square = $('sampleSquare');
        const theoretical = count !== null;
        const unknown = !standard && !theoretical;
        const boundary = theoretical ? n/4 : clamp(edge.line-point.x,0,1);
        const left = ink(edge.left), right = ink(edge.right);
        $('leftInput').textContent = rgb(edge.left);
        $('rightInput').textContent = rgb(edge.right);
        $('edgeSides').style.setProperty('--left',left);
        $('edgeSides').style.setProperty('--right',right);
        square.style.background = 'linear-gradient(to right,'+left+' '+100*boundary+'%,'+right+' '+100*boundary+'%)';
        for (const dot of square.children) dot.hidden = unknown;
        $('edgeCount').textContent = n === null ? 'Indéterminée' : n+' à gauche · '+(4-n)+' à droite';
        square.setAttribute('aria-label','Couverture théorique · '+$('edgeCount').textContent);
        $('edgeLocation').textContent = theoretical ? 'Motif standard simulé' :
            unknown ? 'Positions non garanties' : 'Positions standard · 4×';
        $('edgeModelNote').textContent = theoretical ? 'Simulation CPU uniquement. Mesures et profil inchangés.' :
            unknown ? 'Aucun échantillon individuel exporté. Couverture partielle inconnue.' :
            'Positions déduites de la géométrie. Seul le pixel résolu est mesuré.';
        for (const b of $('coverageChoice').children) press(b.id, b.value === String(count));
    }

    function details() {
        const {x,y} = point;
        const n = count ?? sampleCount(x);
        const result = resolveModels(edge,n,encode);
        const gpu = read('msaa',x,y);
        diagram(n);
        $('edgeMode').textContent = count === null ? 'Moyenne équipondérée · CPU' : 'Simulation · gauche '+count*25+' %';
        const values = {single:read('single',x,y), msaa:gpu, legacy:result?.legacy,
                        ideal:result?.ideal, late:{after:result?.late}};
        for (const key of keys) {
            const {before,after} = values[key] || {};
            const cells = $('resolve-'+key).cells;
            const linear = key === 'legacy' || (!hdr && key !== 'ideal') ? before?.map(v => v/255) : before;
            cells[1].textContent = linear ? rgb(linear.map(v => Math.round(v*1000)/1000)) : '—';
            cells[1].title = linear ? linear.join(' · ') : 'Aucune valeur linéaire disponible';
            cells[2].textContent = after ? rgb(after) : '—';
        }
        if (!result) {
            $('edgeDiff').textContent = 'Prédiction indisponible à cette frontière.';
            $('edgeReason').textContent = 'Choisissez une part gauche pour explorer une hypothèse CPU.';
            return;
        }
        const {legacy,ideal,late,mean,clipped} = result;
        const c = channelIndex;
        const delta = legacy.after[c]-late[c];
        const error = gpu.after[c]-(hdr ? ideal : legacy).after[c];
        const signed = v => (v>0 ? '+' : '')+numeric(v);
        const channel = ['Rouge','Vert','Bleu'][c];
        $('edgeDiff').textContent = count === null
            ? channel+' · GPU '+numeric(gpu.before[c])+(hdr ? ' / HDR idéal '+numeric(ideal.before[c])
                : ' / CPU '+legacy.before[c]+' · Moyenne '+numeric(mean[c]))+' · Δ SDR '+signed(error)
            : channel+' · Simulation SDR · '+legacy.after[c]+' contre '+late[c];
        $('edgeReason').textContent = 'Écrêtage linéaire '+numeric(ideal.before[c]-clipped[c])+
            ' · Arrondi CPU '+signed(legacy.before[c]-mean[c])+' · Effet de l’ordre '+signed(delta)+' codes';
    }

    function profile() {
        const w = curve.clientWidth, h = curve.clientHeight;
        if (!w || !h) return;
        const ratio = window.devicePixelRatio || 1;
        curve.width = Math.round(w*ratio);
        curve.height = Math.round(h*ratio);
        const c = curve.getContext('2d');
        c.scale(ratio,ratio);
        const half = 5;
        const start = clamp(Math.floor(edge.line)-half,point.x-2*half,point.x);
        const dx = (w-52)/(2*half), top = 10, bottom = h-23;
        const px = i => 34+i*dx;
        const samples = Array.from({length:2*half+1},(_,i) => {
            const x = start+i;
            const ref = resolveModels(edge,sampleCount(x),encode);
            const value = (v, unorm) => v[phase][channelIndex]/(phase === 'before' && unorm ? 255 : 1);
            return {
                single:value(read('single',x,point.y),!hdr), msaa:value(read('msaa',x,point.y),!hdr),
                legacy:ref && value(ref.legacy,true), ideal:ref && ref.ideal[phase][channelIndex],
                late:phase === 'after' && ref ? ref.late[channelIndex] : null
            };
        });
        const max = phase === 'after' ? 255 : Math.max(1,...samples.map(s => s.ideal ?? 0));
        const py = v => bottom-(bottom-top)*v/max;
        graphBounds = {start,dx,half};
        c.font = '11px Consolas, monospace';
        c.textAlign = 'right';
        c.textBaseline = 'middle';
        c.fillStyle = '#b7c4d4';
        for (const v of [0,phase === 'after' ? 128 : max/2,max]) {
            c.fillText(numeric(v),26,py(v));
            c.fillStyle = '#3a4450';
            c.fillRect(34,Math.round(py(v)),w-52,1);
            c.fillStyle = '#b7c4d4';
        }
        c.textAlign = 'center';
        samples.forEach((_,i) => {
            if (dx>=32 || (i-half)%2===0) c.fillText(start+i,px(i),h-8);
        });
        c.fillStyle = '#e0eaf424';
        c.fillRect(px(point.x-start)-5,top-3,10,bottom-top+6);
        // Draw predictions under the measurements. Gaps are intentional
        // when sample positions are unknown, even if both endpoints agree.
        for (const key of ['ideal','late','legacy','single','msaa']) {
            if (hidden.has(key) || (phase === 'before' && key === 'late')) continue;
            c.strokeStyle = c.fillStyle = colors[key];
            c.lineWidth = key === 'msaa' ? 2 : 1.6;
            c.setLineDash(({legacy:[6,3],late:[2,3],single:[4,4]})[key] || []);
            c.beginPath();
            let join = false;
            samples.forEach((s,i) => {
                if (s[key] === null) { join = false; return; }
                if (join) c.lineTo(px(i),py(s[key]));
                else c.moveTo(px(i),py(s[key]));
                join = true;
            });
            c.stroke();
            c.setLineDash([]);
            if (key === 'msaa' || key === 'single') samples.forEach((s,i) => {
                const x = px(i), y = py(s[key]);
                if (key === 'single') c.strokeRect(x-4,y-4,8,8);
                else { c.beginPath(); c.arc(x,y,3,0,2*Math.PI); c.fill(); }
            });
        }
        const values = samples[point.x-start];
        const value = key => values?.[key] == null ? '—' : numeric(values[key]);
        $('edgeGraphNote').textContent = (phase === 'after' ? 'SDR' : 'Linéaire')+
            ' · x = '+point.x+' · 1× '+value('single')+' · 4× '+value('msaa')+
            ' · Legacy '+value('legacy')+' · HDR '+value('ideal')+(phase === 'after' ? ' · Mélange '+value('late') : '');
        curve.setAttribute('aria-label',$('edgeGraphNote').textContent);
    }

    function refresh() {
        if (!frames || root.hidden) return;
        $('edgeCoord').textContent = 'x '+point.x+' · y '+point.y;
        $('edgeHold').textContent = locked ? 'Figé' : 'Suivi';
        press('edgeHold',locked);
        for (const k of [8,16,32,64]) press('edgeZoom'+k,zoom === k);
        for (let i=0; i<3; i++) press('edgeCh'+i,i === channelIndex);
        press('edgeLinear',phase === 'before');
        press('edgeSDR',phase === 'after');
        $('series-late').hidden = phase === 'before';
        crops.forEach(drawCrop);
        details();
        profile();
    }

    function graphPick(e,click) {
        if (!graphBounds || (locked && !click)) return;
        const {start,dx,half} = graphBounds;
        const x = start+clamp(Math.round((e.clientX-curve.getBoundingClientRect().left-34)/dx),0,2*half);
        if (!click && x === point.x) return;
        place(x,point.y,click && !(locked && x === point.x),true);
    }

    for (const [i,[u,v]] of standard4x.entries()) {
        const dot = document.createElement('span');
        dot.style.left = u*100+'%';
        dot.style.top = v*100+'%';
        dot.textContent = i;
        $('sampleSquare').append(dot);
    }
    for (const key of keys) {
        const row = $('edgeTable').tBodies[0].insertRow();
        row.id = 'resolve-'+key;
        const th = document.createElement('th');
        th.style.color = colors[key];
        th.textContent = names[key];
        row.append(th);
        row.insertCell();
        row.insertCell();
        const id = 'series-'+key;
        choice('edgeLegend',id,names[key],() => {
            if (hidden.has(key)) hidden.delete(key);
            else hidden.add(key);
            press(id,!hidden.has(key));
            profile();
        });
        $(id).style.setProperty('--lineColor',colors[key]);
        press(id,true);
    }
    for (const k of [null,0,1,2,3,4]) {
        const id = 'cover'+(k ?? 'Auto');
        choice('coverageChoice',id,k === null ? 'Auto' : k*25+' %',() => { count=k; details(); });
        $(id).value = String(k);
    }
    for (const k of [8,16,32,64]) {
        choice('edgeZoom','edgeZoom'+k,k+'×',() => { zoom=k; place(point.x,point.y,locked,true); });
    }
    for (const [i,label] of ['R','V','B'].entries()) {
        choice('edgeChannel','edgeCh'+i,label,() => { channelIndex=i; refresh(); });
    }
    $('edgeLinear').onclick = () => { phase='before'; refresh(); };
    $('edgeSDR').onclick = () => { phase='after'; refresh(); };
    $('edgeGrid').onchange = refresh;
    $('edgeHold').onclick = () => { locked=!locked; refresh(); };
    $('edgeCenter').onclick = () => chooseEdge(boundaries.indexOf(edge));
    $('edgeChoice').onchange = e => chooseEdge(Number(e.target.value));
    $('previousEdge').onclick = () => chooseEdge((boundaries.indexOf(edge)+boundaries.length-1)%boundaries.length);
    $('nextEdge').onclick = () => chooseEdge((boundaries.indexOf(edge)+1)%boundaries.length);
    curve.onpointermove = e => { if (e.pointerType !== 'touch') graphPick(e,false); };
    curve.onclick = e => graphPick(e,true);
    document.addEventListener('keydown',e => {
        if (root.hidden || !frames || e.ctrlKey || e.metaKey || e.altKey || $('guide').open || e.target.matches('select,input')) return;
        if (e.key === 'Escape') { locked=false; refresh(); }
        else if (arrows[e.key]) {
            const [dx,dy] = arrows[e.key];
            place(point.x+dx,point.y+dy,true,true);
        } else return;
        e.preventDefault();
    });
    new ResizeObserver(() => {
        if (!root.hidden && frames) place(point.x,point.y,locked,true);
    }).observe(curve);

    async function fetchEdges() {
        const load = async samples => {
            const index = chartIndex(chartManifest,edgeExtent,samples);
            const {m,planes:{before,after}} = await decodeChart(index);
            return {m,planes:{before,after}};
        };
        const [single,msaa] = await Promise.all([load(1),load(4)]);
        hdr = msaa.planes.before instanceof Float32Array;
        standard = msaa.m.standardSampleLocations;
        boundaries = chartBoundaries(msaa.m);
        for (const [i,b] of boundaries.entries()) {
            const text = 'L'+(b.row+1)+' · '+caption(b.left)+' → '+caption(b.right)+' · x '+numeric(b.line);
            $('edgeChoice').add(new Option(text+(Number.isInteger(b.line) ? ' · témoin' : ''),i));
        }
        $('edgeProvenance').textContent = 'Vulkan · '+msaa.m.width+' × '+msaa.m.height+
            ' · Images '+single.m.frame+' (1×) et '+msaa.m.frame+' (4×)';
        frames = {single,msaa};
        $('edgeStatus').hidden = true;
        $('edgeContent').hidden = false;
        chooseEdge(3);
    }

    return show => {
        root.hidden = !show;
        if (!show) return;
        if (frames) { refresh(); return; }
        if (loading) return;
        $('edgeStatus').textContent = 'Lecture des deux captures Vulkan…';
        loading = fetchEdges().catch(error => {
            loading = null;
            $('edgeStatus').textContent = 'Frontières MSAA indisponibles. '+error.message;
        });
    };
}
