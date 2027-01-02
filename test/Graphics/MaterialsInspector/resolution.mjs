// Input and output coordinates are local to displayArea. Only after spans the swapchain.
export function viewRGB({layout,after}) {
    const {displayArea:a,displayExtent:d} = layout;
    if (a.width === d.width && a.height === d.height) return after;
    const out = new Uint8Array(3*a.width*a.height);
    for (let y=0; y<a.height; ++y) {
        const start = 3*((a.y+y)*d.width+a.x);
        out.set(after.subarray(start,start+3*a.width),3*y*a.width);
    }
    return out;
}

export function pixelFootprint({layout,before}, x, y) {
    const {renderExtent:r,displayArea:a} = layout;
    const sx = (x+.5)*r.width/a.width-.5, sy = (y+.5)*r.height/a.height-.5;
    const ix = Math.floor(sx), iy = Math.floor(sy);
    const u = sx-ix, v = sy-iy;
    const taps = [], linear = [0,0,0];
    for (let j=0; j<2; ++j) for (let i=0; i<2; ++i) {
        const tx = Math.min(r.width-1,Math.max(0,ix+i)), ty = Math.min(r.height-1,Math.max(0,iy+j));
        const k = 3*(ty*r.width+tx), weight = (i ? u : 1-u)*(j ? v : 1-v);
        const rgb = Array.from(before.subarray(k,k+3), value => before instanceof Uint8Array ? value/255 : value);
        taps.push({tx,ty,rgb,weight});
        for (let c=0; c<3; ++c) linear[c] += weight*rgb[c];
    }
    return {sx,sy,taps,linear};
}

// RGB errors in 8-bit codes. Percentiles use max |RGB| per pixel. SSIM uses
// Rec.709 luma on SDR codes, population moments in disjoint 8x8 windows,
// clipped to the selection and weighted by their actual pixel counts.
export function resolutionMetrics(a,b,width,roi) {
    if (!width || !a.length || a.length !== b.length || a.length%(3*width)) throw Error('Incompatible RGB views');
    const height = a.length/(3*width);
    const {x=0,y=0,w=width,h=height} = roi || {};
    if (![x,y,w,h].every(Number.isInteger) || x<0 || y<0 || w<1 || h<1 || x+w>width || y+h>height)
        throw Error('Invalid region');
    const n = w*h, hist = new Uint32Array(256), c1 = 2.55**2, c2 = 7.65**2;
    let sum=0, squared=0, score=0, max=-1, peak=0;
    for (let by=y; by<y+h; by+=8) for (let bx=x; bx<x+w; bx+=8) {
        const right = Math.min(bx+8,x+w), bottom = Math.min(by+8,y+h);
        const count = (right-bx)*(bottom-by);
        let s=0,t=0,ss=0,tt=0,st=0;
        for (let row=by; row<bottom; ++row) for (let col=bx; col<right; ++col) {
            const p = row*width+col, i = 3*p;
            const r = Math.abs(a[i]-b[i]), g = Math.abs(a[i+1]-b[i+1]), blue = Math.abs(a[i+2]-b[i+2]);
            const d = Math.max(r,g,blue);
            if (d>max) {max=d; peak=p;}
            sum += r+g+blue;
            squared += r*r+g*g+blue*blue;
            hist[d]++;
            const l = .2126*a[i]+.7152*a[i+1]+.0722*a[i+2], k = .2126*b[i]+.7152*b[i+1]+.0722*b[i+2];
            s+=l; t+=k; ss+=l*l; tt+=k*k; st+=l*k;
        }
        const u = s/count, v = t/count;
        const contrast = (2*(st/count-u*v)+c2)/((ss/count-u*u)+(tt/count-v*v)+c2);
        score += count*((2*u*v+c1)/(u*u+v*v+c1))*contrast;
    }
    const rank = q => {
        let left = Math.ceil(q*n);
        for (let i=0; i<hist.length; ++i) if ((left-=hist[i])<=0) return i;
    };
    const rmse = Math.sqrt(squared/(3*n));
    return {n,exact:hist[0],overOne:n-hist[0]-hist[1],mae:sum/(3*n),rmse,
        psnr:20*Math.log10(255/rmse),ssim:score/n,p95:rank(.95),p99:rank(.99),max,peak};
}
