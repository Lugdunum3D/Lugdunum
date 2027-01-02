// Windows x64 / Ninja for the compiled checks. Offline replay needs only Node.
import {spawnSync} from 'node:child_process';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync} from 'node:fs';
import {delimiter, join, resolve} from 'node:path';
import {parseArgs} from 'node:util';

const usage = [
    'node run-validation.mjs <build> [--cpu-only | --full] [--output <parent>]',
    'node run-validation.mjs <exports> --offline [--output <parent>]',
    'Default: CPU checks. Full opens Vulkan test windows with synchronization validation.',
    'Offline reads materials/ (or captures/) and charts/ from the exports directory.'
].join('\n');

function options() {
    const {values,positionals} = parseArgs({allowPositionals:true, options:{
        'cpu-only':{type:'boolean'}, full:{type:'boolean'}, offline:{type:'boolean'},
        output:{type:'string'}, help:{type:'boolean',short:'h'}
    }});
    if (values.help) { console.log(usage); return; }
    const modes = ['cpu-only','full','offline'].filter(k => values[k]);
    if (positionals.length !== 1 || !positionals[0] || modes.length > 1 || values.output === '') throw Error(usage);
    const mode = modes[0] ?? 'cpu-only';
    const input = resolve(positionals[0]);
    const parent = resolve(values.output ?? join(mode === 'offline' ? 'build' : input,'pbr-validation'));
    if (!existsSync(input)) throw Error('Missing input directory ' + input);
    return {mode,input,parent};
}

function compile(input, full, step) {
    const cache = readFileSync(join(input,'CMakeCache.txt'),'utf8');
    const setting = key => cache.match(new RegExp('^'+key+':[^=]+=(.*)$','m'))?.[1];
    if (setting('CMAKE_PROJECT_NAME') !== 'Lugdunum') throw Error('Expected a Lugdunum build directory.');
    if (setting('CMAKE_GENERATOR') !== 'Ninja') throw Error('Configure a single-configuration Ninja build.');
    const required = full ? ['BUILD_TESTS','BUILD_GPU_TESTS','BUILD_SAMPLES'] : ['BUILD_TESTS'];
    for (const flag of required) {
        if (!/^(ON|1|TRUE|YES)$/i.test(setting(flag))) throw Error('Reconfigure with -D'+flag+'=ON');
    }
    const suites = full ? ['System','Math','Graphics'] : ['Graphics'];
    const targets = ['lug-pbr-reference', ...suites.map(s => 'run'+s+'UnitTests')];
    if (full) targets.push('lug-render-resolution-tests','lug-image-readback-tests','lug-materials-capture-tests','lug-emissive-chart-tests');
    step('compile','cmake',['--build',input,'--parallel','6','--target',...targets],{timeout:1200000});

    const paths = [join(input,'lib')];
    const deps = setting('VCPKG_INSTALLED_DIR'), triplet = setting('VCPKG_TARGET_TRIPLET');
    if (deps && triplet) paths.push(join(deps,triplet,'bin'));
    process.env.PATH = [...paths,process.env.PATH].join(delimiter);
    return suites;
}

function capture(input, output, ctest, step) {
    writeFileSync(join(output,'vk_layer_settings.txt'),[
        'khronos_validation.validate_sync = true',
        'khronos_validation.report_flags = error,warn,info',
        'khronos_validation.debug_action = VK_DBG_LAYER_ACTION_LOG_MSG',
        'khronos_validation.log_filename = stdout',''
    ].join('\n'));
    process.env.VK_INSTANCE_LAYERS = 'VK_LAYER_KHRONOS_validation';
    process.env.VK_LAYER_VALIDATE_SYNC = 'true';
    process.env.VK_LAYER_SETTINGS_PATH = output;
    ctest('graphics.image-readback',true);
    ctest('graphics.capture.disabled',true);
    ctest('graphics.render-resolution');
    ctest('graphics.capture.render-resolution',true);
    ctest('graphics.capture.hdr-presentation-msaa',true);

    // Seven export invocations also run the corresponding windowed assertions.
    const cwd = join(input,'samples','materials');
    const materials = join(output,'materials'), charts = join(output,'charts');
    mkdirSync(materials);
    mkdirSync(charts);
    for (const samples of [1,4]) {
        const aa = samples === 4 ? ['--msaa'] : [];
        for (const scene of ['grid','iron']) {
            const flags = scene === 'iron' ? ['--textured'] : [];
            step(scene+'-'+samples+'x',join(cwd,'lug-materials-capture-tests.exe'),
                [...flags,...aa,'--export',materials],{cwd,gpu:true});
        }
        step('chart-'+samples+'x',join(cwd,'lug-emissive-chart-tests.exe'),
            [...aa,'--export',charts],{cwd,gpu:true});
    }
    const resolution = join(output,'resolution');
    mkdirSync(resolution);
    step('resolution',join(cwd,'lug-materials-capture-tests.exe'),
        ['--hdr-presentation','--export',resolution],{cwd,gpu:true});
}

function replay(root, output, script) {
    const sources = ['materials','captures'].map(d => join(root,d)).filter(existsSync);
    if (sources.length !== 1) throw Error('Expected one materials/ or captures/ directory in '+root);
    const charts = join(root,'charts');
    if (!existsSync(charts)) throw Error('Missing chart directory '+charts);
    const html = join(output,'Materials.html');
    const resolution = join(root,'resolution');
    script('build',sources[0],html,'--charts',charts,...(existsSync(resolution) ? ['--resolution',resolution] : []));
    if (existsSync(resolution)) {
        script('verify-metrics');
        script('verify-resolution',resolution,sources[0],html);
    }
    script('verify-charts',charts,html);
    script('verify',sources[0],html);
    console.log('Verified report:',html);
}

function run({mode,input,parent}) {
    mkdirSync(parent,{recursive:true});
    const output = mkdtempSync(join(parent,mode+'-'));
    const summary = {mode,input,output,status:'failed',steps:[]};
    console.log('Validation directory:',output);

    function step(name, binary, args, {cwd, gpu = false, timeout = 120000} = {}) {
        const log = name+'.log';
        const record = {name,log,status:'failed'};
        summary.steps.push(record);
        console.log('Running',name);
        const result = spawnSync(binary,args,{
            // Keep the developer console's code page for MSVC /showIncludes.
            cwd, timeout, windowsHide:name !== 'compile', encoding:'utf8', maxBuffer:16*1024*1024
        });
        const text = [result.stdout,result.stderr,result.error?.message].filter(Boolean).join('\n');
        writeFileSync(join(output,log),text);
        if (result.error) throw result.error;
        if (gpu && /Validation Error|SYNC-HAZARD|VUID-/i.test(text)) throw Error('Vulkan validation error');
        if (result.status === 77 || (result.status === 0 && /\*{3}Skipped/.test(text))) {
            record.status = summary.status = 'skipped';
            throw Error('Required test skipped. The campaign is incomplete.');
        }
        if (result.status !== 0) throw Error(binary+' exited with '+(result.signal ?? result.status));
        if (gpu && (!text.includes('CURRENT-VALIDATION-ENABLED') || !/ - Synchronization\s*$/m.test(text))) {
            throw Error('Cannot confirm Vulkan synchronization validation. Check VK_LAYER_PATH and the layer log.');
        }
        if (gpu) record.synchronization = true;
        if (name.endsWith('UnitTests')) {
            const count = text.match(/\[\s*PASSED\s*\]\s+(\d+) tests?\./);
            if (!Number(count?.[1])) throw Error('No passing tests reported by '+name);
            record.tests = Number(count[1]);
        }
        record.status = 'passed';
    }

    const script = (name,...args) => step(name,process.execPath,[join(import.meta.dirname,name+'.mjs'),...args]);
    const ctest = (test,gpu = false) => step(test,'ctest',[
        '--test-dir',input,'--no-tests=error','-V','-R','^'+test.replaceAll('.','[.]')+'$'
    ],{gpu});

    try {
        if (mode !== 'offline') {
            const suites = compile(input,mode === 'full',step);
            // A filter left in a developer shell could silently run zero tests.
            process.env.GTEST_FILTER = '*';
            process.env.GTEST_COLOR = 'no';
            for (const suite of suites) ctest(suite+'UnitTests');
            const csv = join(output,'exposure.csv');
            step('reference',join(input,'test','lug-pbr-reference.exe'),[csv]);
            script('verify-exposure',csv);
        }
        if (mode === 'full') capture(input,output,ctest,step);
        if (mode !== 'cpu-only') replay(mode === 'offline' ? input : output,output,script);
        summary.status = 'passed';
    } catch (error) {
        summary.error = error.message;
        const last = summary.steps.at(-1);
        if (last && last.status !== 'passed') console.error('See',join(output,last.log));
    }
    writeFileSync(join(output,'validation.json'),JSON.stringify(summary,null,2)+'\n');
    console.log(mode,summary.status);
    if (summary.error) console.error(summary.error);
    process.exitCode = {passed:0,failed:1,skipped:77}[summary.status];
}

try {
    const config = options();
    if (config) run(config);
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
