import * as assert from "../assert.js";
import { instantiate } from "./wast-wrapper.js";

// Neither [[GetOwnProperty]] nor [[GetPrototypeOf]] of a Wasm GC object can run user code, so SafePromiseResolve
// settles a promise with one synchronously.

const instance = instantiate(`
    (module
        (type (struct (field i32)))
        (type (array i32))
        (func (export "makeStruct") (result (ref 0))
            (struct.new 0 (i32.const 42)))
        (func (export "makeArray") (result (ref 1))
            (array.new 1 (i32.const 0) (i32.const 4)))
    )
`);

async function settlesSynchronously(value) {
    const { promise } = Promise.withResolvers();
    $vm.safeResolvePromise(promise, value);
    const order = [];
    const settled = promise.then((result) => {
        order.push("promise");
        assert.truthy(result === value, "the promise should be fulfilled with the Wasm GC object");
    });
    const next = Promise.resolve().then(() => order.push("next"));
    await Promise.all([settled, next]);
    assert.eq(order.join(), "promise,next");
}

async function test() {
    await settlesSynchronously(instance.exports.makeStruct());
    await settlesSynchronously(instance.exports.makeArray());
}

await assert.asyncTest(test());
