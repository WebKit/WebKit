import * as assert from "../assert.js";

async function test() {
    let threw = false;
    try {
        await import("./fixed-table0-unsealed-eval-failure/entry.wasm");
    } catch (e) {
        assert.instanceof(e, WebAssembly.RuntimeError);
        threw = true;
    }
    assert.eq(threw, true);

    const { table, callIt, f2 } = globalThis.__getUnsealedWasmExports();
    for (let i = 0; i < wasmTestLoopCount; ++i)
        assert.eq(callIt(1, i), i + 10);

    table.set(1, f2);
    assert.eq(callIt(1, 5), 25);

    table.set(1, null);
    assert.throws(() => callIt(1, 5), WebAssembly.RuntimeError, "call_indirect to a signature that does not match");
}

await assert.asyncTest(test());
