// Optional end-to-end checks for locally generated, trusted Materials reports.
// Run with Node 24 and Edge or another Chromium executable in LUG_BROWSER.
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {EventEmitter, once} from 'node:events';
import {existsSync, mkdtempSync, readFileSync, realpathSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {setTimeout as delay} from 'node:timers/promises';
import {pathToFileURL} from 'node:url';

if (process.argv.length !== 4) throw Error('Usage: node verify-browser.mjs <with-charts.html> <materials-only.html>');
const [report,plain] = process.argv.slice(2).map(file => pathToFileURL(realpathSync(file)).href);
assert.notEqual(report,plain);
const binary = process.env.LUG_BROWSER || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe';
const profile = mkdtempSync(join(tmpdir(),'lug-inspector-'));
const browser = spawn(binary,[
    '--headless=new','--disable-gpu','--disable-background-networking','--disable-extensions',
    '--no-first-run','--no-default-browser-check','--disable-sync','--disable-component-update',
    '--remote-debugging-port=0','--remote-debugging-address=127.0.0.1','--user-data-dir='+profile,'about:blank'
],{windowsHide:true,stdio:'ignore'});
const errors = [];
browser.on('error',error => errors.push(error.message));
let socket, serial = 0;

async function until(test, label) {
    const start = Date.now();
    while (!await test()) {
        if (errors.length) throw Error(errors.join('\n'));
        if (browser.exitCode !== null || Date.now()-start > 15000) throw Error('Could not load '+label);
        await delay(60);
    }
}

// Listen continuously, including the gaps between interactions.
const replies = new EventEmitter();
function receive(event) {
    const msg = JSON.parse(event.data);
    if (msg.method === 'Runtime.exceptionThrown') errors.push(JSON.stringify(msg.params.exceptionDetails));
    if (msg.method === 'Runtime.consoleAPICalled' && msg.params.type === 'error') errors.push(JSON.stringify(msg.params.args));
    if (msg.id) replies.emit(String(msg.id),msg);
}

async function send(method, params = {}) {
    const id = ++serial;
    const reply = once(replies,String(id),{signal:AbortSignal.timeout(15000)});
    socket.send(JSON.stringify({id,method,params}));
    const [msg] = await reply;
    if (msg.error) throw Error(msg.error.message);
    return msg.result;
}

async function evaluate(expression) {
    const r = await send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
    if (r.exceptionDetails) throw Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
    return r.result.value;
}
const ready = expression => until(() => evaluate(expression),expression);
const click = id => evaluate('document.getElementById('+JSON.stringify(id)+').click()');
const resize = width => send('Emulation.setDeviceMetricsOverride',{width,height:900,deviceScaleFactor:1,mobile:false});
async function open(url) {
    const loaded = await send('Page.navigate',{url});
    if (loaded.errorText) throw Error(loaded.errorText);
    await ready('location.href === '+JSON.stringify(url)+' && document.readyState === "complete"');
}
async function fit() {
    await evaluate('new Promise(done=>requestAnimationFrame(()=>requestAnimationFrame(()=>done(true))))');
    assert.ok(await evaluate('document.documentElement.scrollWidth <= document.documentElement.clientWidth'),
        'Horizontal overflow at '+await evaluate('innerWidth'));
}

async function checkCharts() {
    const loaded = 'document.getElementById("chartContent")?.hidden === false';
    await open(report);
    await ready(loaded);
    for (const aa of ['noAA','msaa4']) {
        await click(aa);
        await ready(loaded);
        const expected = aa === 'noAA' ? 'chart-1x-1280x720' : 'chart-4x-1280x720';
        assert.equal(await evaluate('document.getElementById("chartContent").dataset.capture'),expected);
        for (const stage of ['showStored','showSDR']) {
            await click(stage);
            assert.deepEqual(await evaluate('Array.from(document.querySelectorAll(".bars"),b=>Array.from(b.children).reduce((n,c)=>n+Number(c.dataset.count),0))'),[16,16,16]);
        }
    }
    await click('level7');
    await click('pair');
    await ready(loaded);
    assert.equal(await evaluate('document.querySelectorAll("#splitGrid button").length'),16);
    await click('cpu');
    await click('preset0');
    assert.equal(await evaluate('document.getElementById("ev").valueAsNumber'),-2);
    await click('preset2');
    await click('boundaries');
    await ready('document.getElementById("edgeContent")?.hidden === false');
    assert.equal(await evaluate('document.getElementById("edgeChoice").options.length'),12);
    const crops = () => evaluate('Array.from(document.querySelectorAll("#edgeCrops canvas"),c=>c.toDataURL())');
    const observed = await crops();
    assert.equal(observed.length,4);
    for (const image of observed) assert.ok(image.startsWith('data:image/png;base64,'));
    await click('cover1');
    assert.deepEqual(await crops(),observed,'Simulated coverage changed measured pixels');
    for (const width of [320,390,768,1280,1920]) {
        await resize(width);
        for (const tab of ['overview','pair','boundaries']) {
            await click(tab);
            if (tab !== 'boundaries') await ready(loaded);
            await fit();
        }
    }
    console.log('PASS chart histograms, split, exposure, MSAA and responsive layouts');
}

async function checkMaterials() {
    await resize(1280);
    await open(plain);
    const frame = key => ready('document.getElementById("stage")?.dataset.capture === '+JSON.stringify(key));
    await frame('iron-4x-plain-home');
    await click('chart');
    assert.ok(await evaluate('document.getElementById("chartViews").hidden && !document.getElementById("chartScene").hidden'));
    for (const scene of ['grid','iron']) {
        await click(scene);
        for (const samples of [1,4]) {
            await click(samples === 1 ? 'one' : 'four');
            await click('home');
            const prefix = scene+'-'+samples+'x-';
            await frame(prefix+'plain-home');
            await click('bloom');
            await frame(prefix+'bloom-home');
            await click('bloom');
            await frame(prefix+'plain-home');
            if (scene === 'iron') {
                for (const angle of [0,10,20,30,40]) {
                    await click('angle'+angle);
                    await frame(prefix+'plain-orbit-'+angle);
                }
            }
        }
    }
    await click('histograms');
    assert.equal(await evaluate('Number(document.getElementById("totalCount").textContent.replace(/[^0-9]/g,""))'),1280*720);
    await click('peak');
    assert.equal(await evaluate('document.getElementById("pin").getAttribute("aria-pressed")'),'true');
    const gpu = await evaluate('Array.from(document.querySelectorAll("#numbers tr:nth-child(3) td"),c=>Number(c.textContent))');
    const loupe = await evaluate('Array.from(document.getElementById("lens").getContext("2d").getImageData(110,110,1,1).data.slice(0,3))');
    assert.deepEqual(gpu,loupe);
    await fit();
    console.log('PASS 18 Materials views, histogram, pixel probe, loupe and CPU-only chart fallback');
}

try {
    const file = join(profile,'DevToolsActivePort');
    await until(() => existsSync(file),'headless browser');
    const port = Number(readFileSync(file,'utf8').split(/\s/)[0]);
    const list = await fetch('http://127.0.0.1:'+port+'/json/list',{signal:AbortSignal.timeout(5000)});
    const page = (await list.json()).find(p => p.type === 'page' && p.url === 'about:blank');
    assert.ok(page,'Missing blank tab in the temporary browser profile');
    socket = new WebSocket(page.webSocketDebuggerUrl);
    socket.addEventListener('message',receive);
    await once(socket,'open',{signal:AbortSignal.timeout(5000)});
    await send('Runtime.enable');
    await send('Page.enable');
    console.log((await send('Browser.getVersion')).product);
    await resize(1280);
    await checkCharts();
    await checkMaterials();
    assert.deepEqual(errors,[]);
    console.log('PASS no browser errors');
} finally {
    if (socket?.readyState === WebSocket.OPEN) {
        socket.send(JSON.stringify({id:++serial,method:'Browser.close'}));
        await delay(500);
        socket.close();
    }
    if (browser.exitCode === null) browser.kill();
    rmSync(profile,{recursive:true,force:true,maxRetries:5,retryDelay:200});
}
