//@ requireOptions("--useWasmIPIntLazyParsing=true")
import * as assert from "../assert.js";

const importCount = 64;
const startCallCount = 2500;

function leb(value) {
    const bytes = [];
    do {
        let byte = value & 0x7f;
        value >>>= 7;
        if (value)
            byte |= 0x80;
        bytes.push(byte);
    } while (value);
    return bytes;
}

function section(id, payload) {
    return [id, ...leb(payload.length), ...payload];
}

function string(text) {
    return [...leb(text.length), ...Array.from(text, c => c.charCodeAt(0))];
}

function body(code) {
    const payload = [0, ...code, 0x0b];
    return [...leb(payload.length), ...payload];
}

const call = index => [0x10, ...leb(index)];
const drop = 0x1a;

function buildModule(startCodeOverride) {
    const imports = [];
    for (let i = 0; i < importCount; ++i)
        imports.push(...string("m"), ...string("f" + i), 0x00, 0);

    const startFunction = importCount;
    const getFunction = importCount + 1;
    const badFunction = importCount + 2;

    const startCode = startCodeOverride ?? (() => {
        const code = [];
        for (let i = 0; i < startCallCount; ++i)
            code.push(...call(0), drop);
        return code;
    })();

    return new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        ...section(1, [2, 0x60, 0, 1, 0x7f, 0x60, 0, 0]),
        ...section(2, [...leb(importCount), ...imports]),
        ...section(3, [3, 1, 0, 0]),
        ...section(7, [2, ...string("get"), 0x00, ...leb(getFunction), ...string("bad"), 0x00, ...leb(badFunction)]),
        ...section(8, leb(startFunction)),
        ...section(10, [3,
            ...body(startCode),
            ...body(call(importCount - 1)),
            ...body([0x41, 0x00, 0x41, 0x00]),
        ]),
    ]);
}

const bytes = buildModule();
const invalidStartBytes = buildModule([0x41, 0x00]);

function makeImports() {
    const state = { startCalls: 0 };
    const m = { };
    for (let i = 0; i < importCount; ++i)
        m["f" + i] = () => i;
    m.f0 = () => ++state.startCalls;
    return { state, imports: { m } };
}

function check(instance, state) {
    assert.eq(state.startCalls, startCallCount);
    assert.eq(instance.exports.get(), importCount - 1);
    assert.throws(() => instance.exports.bad(), WebAssembly.CompileError, "");
}

async function test() {
    for (let i = 0; i < 3; ++i) {
        {
            const { state, imports } = makeImports();
            const module = await WebAssembly.compile(bytes);
            check(await WebAssembly.instantiate(module, imports), state);
        }
        {
            const { state, imports } = makeImports();
            const { instance } = await WebAssembly.instantiate(bytes, imports);
            check(instance, state);
        }
        {
            const { state, imports } = makeImports();
            check(new WebAssembly.Instance(new WebAssembly.Module(bytes), imports), state);
        }
        {
            const { state, imports } = makeImports();
            const module = await $vm.createWasmStreamingCompilerForCompile(compiler => {
                compiler.addBytes(bytes);
            });
            check(await WebAssembly.instantiate(module, imports), state);
        }
        {
            const { state, imports } = makeImports();
            const { instance } = await $vm.createWasmStreamingCompilerForInstantiate(compiler => {
                compiler.addBytes(bytes);
            }, imports);
            check(instance, state);
        }
        {
            const { imports } = makeImports();
            const module = await $vm.createWasmStreamingCompilerForCompile(compiler => {
                compiler.addBytes(invalidStartBytes);
            });
            let caught = null;
            try {
                await WebAssembly.instantiate(module, imports);
            } catch (e) {
                caught = e;
            }
            assert.instanceof(caught, WebAssembly.CompileError);
        }
    }
}

await assert.asyncTest(test());
