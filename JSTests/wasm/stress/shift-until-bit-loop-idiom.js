import { instantiate } from "../wabt-wrapper.js";
import * as assert from "../assert.js";

// The normalization loop of musl's fmodf(): shift x left until it reaches the bound, counting down e.
// OMG replaces it with a count of leading zeros, so check every exit value against the loop, for each
// power-of-two bound the replacement accepts and around its edges.
function makeLoop(name, bound) {
    return `
  (func (export "${name}") (param $x i32) (param $e i32) (param $which i32) (result i32)
    (local $c i32) (local $t i32)
    (loop $loop
      (local.set $e (i32.sub (local.get $e) (i32.const 1)))
      (local.set $c (i32.lt_u (local.get $x) (i32.const ${bound})))
      (local.set $x (local.tee $t (i32.shl (local.get $x) (i32.const 1))))
      (br_if $loop (local.get $c)))
    (select (local.get $x)
      (select (local.get $e)
        (select (local.get $t) (local.get $c) (i32.eq (local.get $which) (i32.const 2)))
        (i32.eq (local.get $which) (i32.const 1)))
      (i32.eqz (local.get $which))))`;
}

const bounds = [2, 0x800000, 0x400000, 1 << 30];
const wat = `(module ${bounds.map((bound, index) => makeLoop(`loop${index}`, bound)).join("")}
  ${makeLoop("notPowerOfTwo", 0x600000)}
  ${makeLoop("tooLargeBound", -0x80000000)}
)`;

function reference(x, e, which, bound) {
    let c, t;
    do {
        e = (e - 1) | 0;
        c = (x >>> 0) < bound ? 1 : 0;
        t = x = x << 1;
    } while (c);
    return [x, e, t, c][which];
}

async function test() {
    const instance = await instantiate(wat, {}, {});
    const { exports } = instance;
    let seed = 3;
    function random() {
        seed = (Math.imul(seed, 1103515245) + 12345) | 0;
        return seed;
    }
    const functions = bounds.map((bound, index) => [exports[`loop${index}`], bound]);
    functions.push([exports.notPowerOfTwo, 0x600000]);
    functions.push([exports.tooLargeBound, 0x80000000]);
    for (let i = 0; i < wasmTestLoopCount; ++i) {
        let x = random() >>> (random() & 31);
        if (!x)
            x = 1;
        if ((i & 7) == 1)
            x = 1 << (i % 31);
        const e = random() % 300;
        const which = (i >> 3) & 3;
        for (const [f, bound] of functions)
            assert.eq(f(x, e, which), reference(x, e, which, bound));
    }
    for (let which = 0; which < 4; ++which)
        assert.eq(exports.tooLargeBound(1, 100, which), reference(1, 100, which, 0x80000000));
}

await assert.asyncTest(test());
