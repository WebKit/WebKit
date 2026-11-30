//@ requireOptions("--thresholdForBBQOptimizeAfterWarmUp=10", "--thresholdForOMGOptimizeAfterWarmUp=300")
import * as assert from "../assert.js";
import { instantiate } from "./wast-wrapper.js";

const functionCount = 16;

let functions = `(func $f0 (param i32) (result (ref null $pair)) (struct.new $pair (local.get 0) (ref.null $pair)))\n`;
for (let i = 1; i < functionCount; ++i)
    functions += `(func $f${i} (export "f${i}") (param i32) (result (ref null $pair)) (struct.new $pair (i32.add (local.get 0) (i32.const ${i})) (call $f${i - 1} (local.get 0))))\n`;

const instance = instantiate(`
  (module
    (type $pair (struct (field i32) (field (ref null $pair))))
    ${functions}
    (func (export "sum") (param $p (ref null $pair)) (result i32)
      (local $sum i32)
      (block $done
        (loop $loop
          (br_if $done (ref.is_null (local.get $p)))
          (local.set $sum (i32.add (local.get $sum) (struct.get $pair 0 (local.get $p))))
          (local.set $p (struct.get $pair 1 (local.get $p)))
          (br $loop)))
      (local.get $sum))
  )
`);

for (let iteration = 0; iteration < wasmTestLoopCount / 10; ++iteration) {
    for (let i = 1; i < functionCount; ++i) {
        const expected = (i + 1) * iteration + (i * (i + 1)) / 2;
        assert.eq(instance.exports.sum(instance.exports[`f${i}`](iteration)), expected);
    }
}
