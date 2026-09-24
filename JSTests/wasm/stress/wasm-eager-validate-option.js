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

testValidateChecksOptionsBeforeBytes();
await assert.asyncTest(testCompileLazyAndAsyncSettlement());
await assert.asyncTest(testInstantiateLazy());
