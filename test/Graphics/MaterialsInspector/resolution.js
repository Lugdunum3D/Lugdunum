function setupResolution() {
    const extra = JSON.parse($('resolution-manifest').textContent);
    const entries = manifest.map((m,i)=>({m,id:'data-'+i})).filter(({m})=>m.scene==='grid' && m.samples===1)
        .concat(extra.map((m,i)=>({m,id:'resolution-data-'+i})));
    const panel=$('resPanel'), image=$('resImage'), ctx=image.getContext('2d',{alpha:false});
    const pair = new Map();
    let inset=false, full=false, bloom=false, diff=false, frozen=true, selecting=false, region;
    let frames, layers, area, globalScore, pointer, loading=false, request;
    let point, split=.5, zoom=1, panX=0, panY=0;
    const math = ()=>$('resMode').value==='math';
    const hdr = ()=>$('resMode').value==='hdr';
    const outer = ()=>full && !hdr();
    const size = a=>a.width+' × '+a.height;
    const rgb = (data,p)=>Array.from(data.subarray(3*p,3*p+3)).join(' ');
    const available = ()=>entries.filter(({m})=>m.pose===(inset?'inset':'home') && m.bloom===bloom);

    function configure() {
        for (const id of ['resA','resB']) {
            const list=$(id);
            list.replaceChildren(...available().map(({m})=>{
                const extent=captureLayout(m).renderExtent;
                return new Option(size(extent),extent.width);
            }));
            list.value = id==='resA' ? (inset?640:1280) : (inset?320:853);
        }
        press('resHome',!inset);
        press('resInset',inset);
        $('resBloom').disabled=inset;
        $('resFull').hidden=!inset;
        full=false;
        frozen=true;
        selecting=false;
        region=null;
        point=null;
        zoom=1; panX=panY=0; split=.5;
        load();
    }

    // Serialize decompressions. A superseded request can never publish its images.
    async function load() {
        press('resBloom',bloom);
        request=['resA','resB'].map(id=>available()[$(id).selectedIndex]);
        if (loading) return;
        loading=true;
        $('resStatus').hidden=false;
        $('resStatus').textContent='Décompression…';
        panel.setAttribute('aria-busy','true');
        try {
            while (request) {
                const wanted=request;
                for (const key of pair.keys()) if (!wanted.includes(key)) pair.delete(key);
                frames=layers=null;
                for (const entry of wanted) {
                    if (pair.has(entry)) continue;
                    const planes=await decodePayload(entry.m,$(entry.id).textContent);
                    if (request!==wanted) break;
                    pair.set(entry,{...planes,m:entry.m,view:viewRGB(planes)});
                }
                if (request!==wanted) continue;
                request=null;
                frames=wanted.map(key=>pair.get(key));
                area=frames[1].layout.displayArea;
                refresh();
                $('resStatus').hidden=true;
            }
        } catch (error) {
            $('resStatus').textContent='Lecture impossible · '+error.message;
            console.error(error);
        } finally {
            loading=false;
            panel.setAttribute('aria-busy','false');
        }
    }

    function surface(data,width,gain=1,other=null) {
        const c=document.createElement('canvas');
        c.width=width;
        c.height=data.length/(3*width);
        const context=c.getContext('2d'), pixels=context.createImageData(c.width,c.height);
        for (let i=0,j=0;i<data.length;i+=3,j+=4) {
            for (let k=0;k<3;k++) pixels.data[j+k]=gain*(other?Math.abs(data[i+k]-other[i+k]):data[i+k]);
            pixels.data[j+3]=255;
        }
        context.putImageData(pixels,0,0);
        return c;
    }

    function compared() {
        const [a,b]=frames;
        return math()?[b.view,b.reference]:[a.view,b.view];
    }

    function refresh() {
        if (!frames) return;
        const [a,b]=frames, [left,right]=compared();
        const label=f=>size(f.layout.renderExtent);
        const title=hdr()?'HDR B · '+label(b):math()?'GPU B · '+label(b):'A · '+label(a);
        const gain=Number($('resGain').value);
        $('resLeft').textContent=diff?'|Δ RGB| × '+gain:title;
        $('resRight').textContent=math()?'CPU B':'B · '+label(b);
        $('resRight').hidden=$('resLine').hidden=diff || hdr();
        $('resGain').hidden=!diff;
        $('resA').disabled=$('resSwap').disabled=math() || hdr();
        $('resFull').disabled=$('resDiff').disabled=hdr();
        press('resFull',outer());
        press('resDiff',diff);
        $('info').textContent='MSAA 1×  ·  Sortie '+size(area)+'  ·  0 EV';
        layers=[surface(left,area.width),surface(right,area.width)];
        if (diff) layers.push(surface(left,area.width,gain,right));
        if (hdr()) layers.push(surface(b.before,b.layout.renderExtent.width,255));
        if (outer()) layers.push(surface(b.after,b.m.displayExtent.width));
        globalScore=resolutionMetrics(left,right,area.width);
        point ??= {x:globalScore.peak%area.width,y:Math.floor(globalScore.peak/area.width)};
        scores();
        drawView();
    }

    function scores() {
        const body=$('resScores');
        body.replaceChildren();
        const row=(label,d)=>{
            const line=document.createElement('div');
            for (const [name,value] of [[label,fmt(d.n)],['MAE',fmt(d.mae,4)],['RMSE',fmt(d.rmse,3)],
                ['PSNR · dB',fmt(d.psnr,2)],['SSIM',fmt(d.ssim,5)],['P95',d.p95],['P99',d.p99],['Max',d.max]]) {
                const cell=document.createElement('span'), caption=document.createElement('small');
                caption.textContent=name;
                cell.append(caption,String(value));
                line.append(cell);
            }
            body.append(line);
        };
        row('Vue · px',globalScore);
        const score=region?resolutionMetrics(...compared(),area.width,region):globalScore;
        if (region) row(region.w+' × '+region.h,score);
        $('resPeak').disabled=!score.max;
        $('resPeak').onclick=()=>{
            if (!frames) return;
            point={x:score.peak%area.width,y:Math.floor(score.peak/area.width)};
            frozen=true;
            if (Math.abs(split-.5)<.08) split=.62;
            magnify(8);
        };
        $('resClear').hidden=!region;
        $('resNote').textContent=(math()?'Calcul GPU B / CPU B':'Qualité GPU A / GPU B')+
            ' · SDR · '+(region?'Zone':'Vue')+' · '+fmt(100*score.exact/score.n,2)+' % identiques · '+
            fmt(score.overOne)+' pixels au-delà de 1 niveau'+(inset?' · Hors vue exclu':'');
    }

    // Keep unusually bright FP16 samples legible even on narrow displays.
    const hdrCode=v=>fmt(v,Math.max(0,4-Math.floor(Math.log10(Math.max(1,Math.abs(v))))));
    function probe() {
        const b=frames[1], {x,y}=point, p=y*area.width+x;
        const [left,right]=compared();
        press('resLock',frozen);
        $('resLock').textContent=frozen?'Libérer':'Fixer';
        $('resX').max=area.width-1;
        $('resY').max=area.height-1;
        $('resX').value=x;
        $('resY').value=y;
        for (const [i,id] of ['A','B'].entries()) {
            const c=$('resLoupe'+id), g=c.getContext('2d');
            g.clearRect(0,0,c.width,c.height);
            g.drawImage(layers[i],15-x,8-y);
            $('resCode'+id).textContent=(math()?(i?'CPU':'GPU'):id)+' · '+rgb(i?right:left,p);
        }
        const {sx,sy,taps,linear}=pixelFootprint(b,x,y);
        $('resTexel').textContent=fmt(sx,2)+' · '+fmt(sy,2);
        const values=taps.map(({tx,ty,weight,rgb})=>[tx+' '+ty,fmt(100*weight,2)+' %',...rgb.map(hdrCode)]);
        if (!$('resTaps').rows.length) for (const row of values) {
            const tr=$('resTaps').insertRow();
            for (const value of row) tr.insertCell();
        }
        values.forEach((row,i)=>row.forEach((v,k)=>$('resTaps').rows[i].cells[k].textContent=v));
        $('resValues').replaceChildren();
        for (const [label,value] of [['HDR interpolé',linear.map(hdrCode).join(' ')],
            ['CPU B · SDR',rgb(b.reference,p)],['GPU B · SDR',rgb(b.view,p)],['Écart max · B',b.error[p]]]) {
            const d=document.createElement('div'), t=document.createElement('span');
            t.textContent=label;
            d.append(t,String(value));
            $('resValues').append(d);
        }
        $('resPrecision').textContent=(inset?'Fenêtre ('+(area.x+x)+', '+(area.y+y)+') · ':'')+
            (b.layout.upscaling==='native'?'B à résolution native':'Interpolation idéale sur CPU · Précision sous-texel Vulkan de '+b.m.subTexelPrecisionBits+' bits')+
            ' · Uncharted 2 · γ 2,2';
    }

    // Pan and split are in output pixels. Pixel probes and ROIs always use view-local coordinates.
    function origin() {
        return {x:outer()?area.x:0,y:outer()?area.y:0};
    }
    function drawView() {
        if (!layers) return;
        const d=outer()?frames[1].m.displayExtent:area, o=origin();
        if (image.width!==d.width || image.height!==d.height) {
            image.width=d.width; image.height=d.height;
        }
        panX=clamp(panX,0,d.width*(1-1/zoom));
        panY=clamp(panY,0,d.height*(1-1/zoom));
        ctx.imageSmoothingEnabled=false;
        ctx.setTransform(zoom,0,0,zoom,-panX*zoom,-panY*zoom);
        if (outer()) ctx.drawImage(layers.at(-1),0,0);
        const paint=i=>ctx.drawImage(layers[i],o.x,o.y,area.width,area.height);
        if (diff || hdr()) paint(2);
        else {
            paint(1);
            ctx.save();
            ctx.beginPath();
            ctx.rect(panX,panY,split*d.width/zoom,d.height/zoom);
            ctx.clip();
            paint(0);
            ctx.restore();
        }
        const percent=v=>v*100+'%';
        $('resLine').style.left=percent(split);
        $('resLine').setAttribute('aria-valuenow',Math.round(split*100));
        $('resFit').textContent=zoom+'×';
        $('resMinus').disabled=zoom===1;
        $('resPlus').disabled=zoom===16;
        $('resGuide').textContent=selecting?'Tracer une zone sur l’image':
            outer()?'Cadre de B · Mesures dans la vue encadrée':
            hdr()?'HDR B · Aperçu linéaire écrêté à 1 · Mesures en SDR':
            zoom>1?'Glisser pour parcourir · Molette pour zoomer':'Glisser pour comparer · Molette pour zoomer · Clic pour fixer la sonde';
        press('resRoi',selecting);
        const box=region || (outer()?{x:0,y:0,w:area.width,h:area.height}:null);
        $('resBox').hidden=!box;
        if (box) Object.assign($('resBox').style,{
            left:percent((box.x+o.x-panX)*zoom/d.width),top:percent((box.y+o.y-panY)*zoom/d.height),
            width:percent(box.w*zoom/d.width),height:percent(box.h*zoom/d.height)});
        $('resMark').hidden=!frozen;
        $('resMark').style.left=percent((point.x+.5+o.x-panX)*zoom/d.width);
        $('resMark').style.top=percent((point.y+.5+o.y-panY)*zoom/d.height);
        probe();
    }
    function magnify(z,u=.5,v=.5,anchor=point) {
        if (!layers) return;
        const o=origin();
        zoom=clamp(z,1,16);
        panX=o.x+anchor.x+.5-u*image.width/zoom;
        panY=o.y+anchor.y+.5-v*image.height/zoom;
        drawView();
    }
    function coords(e) {
        const r=image.getBoundingClientRect(), u=(e.clientX-r.x)/r.width, v=(e.clientY-r.y)/r.height, o=origin();
        const x=Math.floor(panX+u*image.width/zoom-o.x), y=Math.floor(panY+v*image.height/zoom-o.y);
        return {u,v,x:clamp(x,0,area.width-1),y:clamp(y,0,area.height-1),inside:x>=0&&x<area.width&&y>=0&&y<area.height};
    }
    const view=$('resView');
    view.onpointerdown=e=>{
        if (!layers || e.button!==0) return;
        const start=coords(e);
        if (!start.inside && (selecting || e.shiftKey)) return;
        const mode=selecting || e.shiftKey?'region':e.target===$('resLine')?'split':
            zoom>1?'pan':diff || hdr()?'probe':'split';
        pointer={start,mode,panX,panY,moved:false};
        view.setPointerCapture(e.pointerId);
    };
    view.onpointermove=e=>{
        if (!layers) return;
        const p=coords(e);
        if (!pointer) {
            if (!frozen && p.inside) {point=p; probe();}
            return;
        }
        const {start,mode}=pointer;
        pointer.moved ||= Math.abs(start.u-p.u)+Math.abs(start.v-p.v)>.003;
        if (!pointer.moved) return;
        if (mode==='region') {
            region={x:Math.min(start.x,p.x),y:Math.min(start.y,p.y),w:Math.abs(start.x-p.x)+1,h:Math.abs(start.y-p.y)+1};
        } else if (mode==='split') split=clamp(p.u,0,1);
        else if (mode==='pan') {
            panX=pointer.panX+(start.u-p.u)*image.width/zoom;
            panY=pointer.panY+(start.v-p.v)*image.height/zoom;
        } else if (p.inside) point=p;
        drawView();
    };
    view.onpointerup=view.onpointercancel=e=>{
        if (!pointer || !layers) {pointer=null; return;}
        if (pointer.mode==='region') {selecting=false; scores();}
        else if (!pointer.moved && pointer.start.inside) {
            point=pointer.start;
            frozen=true;
            image.focus({preventScroll:true});
        }
        pointer=null;
        drawView();
    };
    view.onwheel=e=>{
        if (!layers || e.ctrlKey) return;
        const p=coords(e);
        if (!p.inside && !outer()) return;
        e.preventDefault();
        if (!frozen && p.inside) point=p;
        const o=origin();
        magnify(zoom*(e.deltaY<0?2:.5),p.u,p.v,{
            x:panX+p.u*image.width/zoom-o.x-.5,
            y:panY+p.v*image.height/zoom-o.y-.5
        });
    };
    $('resLine').onkeydown=e=>{
        if (!['ArrowLeft','ArrowRight'].includes(e.key)) return;
        e.preventDefault();
        split=clamp(split+(e.key==='ArrowLeft'?-.05:.05),0,1);
        drawView();
    };
    image.onkeydown=e=>{
        if (!layers) return;
        const step={ArrowLeft:[-1,0],ArrowRight:[1,0],ArrowUp:[0,-1],ArrowDown:[0,1]}[e.key];
        if (step) {
            point.x=clamp(point.x+step[0],0,area.width-1);
            point.y=clamp(point.y+step[1],0,area.height-1);
            frozen=true;
            magnify(zoom);
        } else if (['-','+','='].includes(e.key)) magnify(zoom*(e.key==='-' ? .5 : 2));
        else return;
        e.preventDefault();
    };
    for (const [id,axis] of [['resX','x'],['resY','y']]) {
        $(id).onfocus=()=>{frozen=true;};
        $(id).onchange=()=>{
            if (!layers) return;
            point[axis]=clamp(Math.round(Number($(id).value)),0,Number($(id).max));
            frozen=true;
            magnify(zoom);
        };
    }
    $('resPlus').onclick=()=>magnify(zoom*2);
    $('resMinus').onclick=()=>magnify(zoom/2);
    $('resFit').onclick=()=>{split=.5; magnify(1);};
    $('resLock').onclick=()=>{frozen=!frozen; drawView();};
    $('resRoi').onclick=()=>{selecting=!selecting; drawView();};
    $('resClear').onclick=()=>{if (layers) {region=null; selecting=false; scores(); drawView();}};
    $('resDiff').onclick=()=>{diff=!diff; refresh();};
    $('resGain').onchange=refresh;
    for (const opt of $('resGain').options) {opt.value=opt.text; opt.text='× '+opt.value;}
    $('resMode').onchange=()=>{diff=false; if (full) zoom=1; full=false; refresh();};
    $('resFull').onclick=()=>{full=!full; zoom=1; refresh();};
    $('resA').onchange=$('resB').onchange=load;
    $('resSwap').onclick=()=>{[$('resA').value,$('resB').value]=[$('resB').value,$('resA').value]; load();};
    $('resBloom').onclick=()=>{bloom=!bloom; load();};
    $('resHome').onclick=$('resInset').onclick=e=>{
        inset=e.currentTarget.id==='resInset';
        if (inset) bloom=false;
        configure();
    };
    for (const id of ['grid','iron','chart']) $(id).addEventListener('click',()=>{
        if (!resolutionActive) return;
        resolutionActive=false;
        request=frames=layers=pointer=null;
        pair.clear();
        document.body.classList.remove('resMode');
        panel.hidden=true;
        press('resolution',false);
    },true);
    $('resolution').hidden=false;
    $('resolution').onclick=()=>{
        if (resolutionActive) return;
        showLab(false);
        resolutionActive=true;
        stop();
        current=null;
        textures.clear();
        document.body.classList.add('resMode');
        press('resolution',true);
        panel.hidden=false;
        configure();
    };
    $('resolution').click();
}
