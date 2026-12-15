//@ requireOptions("--useWasmIPIntLazyParsing=true")
import * as assert from '../assert.js';
import Builder from '../Builder.js';

const invalidBytes = new Builder()
    .setChecked(false)
    .Type().End()
    .Function().End()
    .Export().Function("f").End()
    .Code()
        .Function("f", { params: [], ret: "i32" })
        .End()
    .End()
    .WebAssembly().get();

const validBytes = new Builder()
    .Type().End()
    .Function().End()
    .Export().Function("f").End()
    .Code()
        .Function("f", { params: [], ret: "i32" })
            .I32Const(42)
        .End()
    .End()
    .WebAssembly().get();

function testValidateChecksOptionsBeforeBytes() {
    assert.truthy(WebAssembly.validate(validBytes));
    assert.falsy(WebAssembly.validate(invalidBytes));
    assert.throws(() => WebAssembly.validate(invalidBytes, { importedStringConstants: 123 }), TypeError, "importedStringConstants");
}

function testValidateEagerVsModuleLazy() {
    assert.falsy(WebAssembly.validate(invalidBytes));
    const module = new WebAssembly.Module(invalidBytes);
    const instance = new WebAssembly.Instance(module);
    assert.throws(() => instance.exports.f(), WebAssembly.CompileError, "");
}

async function testCompileLazyAndAsyncSettlement() {
    let settledSynchronously = false;
    const validPromise = WebAssembly.compile(validBytes).then(module => {
        settledSynchronously = true;
        return module;
    });
    assert.falsy(settledSynchronously);
    const validModule = await validPromise;
    assert.truthy(settledSynchronously);
    assert.eq(new WebAssembly.Instance(validModule).exports.f(), 42);

    const invalidModule = await WebAssembly.compile(invalidBytes);
    const instance = new WebAssembly.Instance(invalidModule);
    assert.throws(() => instance.exports.f(), WebAssembly.CompileError, "");
}

async function testInstantiateLazy() {
    const { instance } = await WebAssembly.instantiate(invalidBytes, {});
    assert.throws(() => instance.exports.f(), WebAssembly.CompileError, "");
}

async function testEagerValidateOption() {
    assert.throws(() => new WebAssembly.Module(invalidBytes, { eagerValidate: true }), WebAssembly.CompileError, "");
    assert.throws(() => new WebAssembly.Module(invalidBytes, { eagerValidate: "yes" }), TypeError, "eagerValidate");

    const lazyModule = new WebAssembly.Module(invalidBytes, { eagerValidate: false });
    assert.throws(() => new WebAssembly.Instance(lazyModule).exports.f(), WebAssembly.CompileError, "");

    let compileCaught = null;
    try {
        await WebAssembly.compile(invalidBytes, { eagerValidate: true });
    } catch (e) {
        compileCaught = e;
    }
    assert.instanceof(compileCaught, WebAssembly.CompileError);

    let instantiateCaught = null;
    try {
        await WebAssembly.instantiate(invalidBytes, {}, { eagerValidate: true });
    } catch (e) {
        instantiateCaught = e;
    }
    assert.instanceof(instantiateCaught, WebAssembly.CompileError);

    const validCompiled = await WebAssembly.compile(validBytes, { eagerValidate: true });
    assert.eq(new WebAssembly.Instance(validCompiled).exports.f(), 42);

    const { instance: validInstantiated } = await WebAssembly.instantiate(validBytes, {}, { eagerValidate: true });
    assert.eq(validInstantiated.exports.f(), 42);
}

testValidateChecksOptionsBeforeBytes();
testValidateEagerVsModuleLazy();
await assert.asyncTest(testCompileLazyAndAsyncSettlement());
await assert.asyncTest(testInstantiateLazy());
await assert.asyncTest(testEagerValidateOption());
