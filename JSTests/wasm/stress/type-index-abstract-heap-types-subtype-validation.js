import * as assert from "../assert.js";

const concreteCast = read("type-index-abstract-heap-types-subtype-validation-concrete-cast.wasm", "binary");
const funcrefToExternref = read("type-index-abstract-heap-types-subtype-validation-funcref-to-externref.wasm", "binary");
const externrefToAnyref = read("type-index-abstract-heap-types-subtype-validation-externref-to-anyref.wasm", "binary");
const i31refToAnyref = read("type-index-abstract-heap-types-subtype-validation-i31ref-to-anyref.wasm", "binary");
const structrefToEqref = read("type-index-abstract-heap-types-subtype-validation-structref-to-eqref.wasm", "binary");

function testSubtypeValidation() {
    new WebAssembly.Module(concreteCast, { eagerValidate: true });

    assert.compileError(funcrefToExternref, "ref.cast");

    assert.compileError(externrefToAnyref, "ref.cast");

    new WebAssembly.Module(i31refToAnyref, { eagerValidate: true });

    new WebAssembly.Module(structrefToEqref, { eagerValidate: true });
}

for (let i = 0; i < wasmTestLoopCount; ++i)
    testSubtypeValidation();
