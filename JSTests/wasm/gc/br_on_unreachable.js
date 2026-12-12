import * as assert from "../assert.js";
import { watToWasm } from "./wast-wrapper.js";

const compile = (wat) => new WebAssembly.Module(watToWasm(wat), { eagerValidate: true });

function testUnreachableBrOn() {
    compile(`
      (module
        (type $s (struct))
        (func
          unreachable
          (loop
            (br_on_null 1 (ref.null $s))
            drop)))
    `);

    compile(`
      (module
        (type $s (struct))
        (func
          (block
            (br 0)
            (loop
              (br_on_null 1 (ref.null $s))
              drop))))
    `);

    compile(`
      (module
        (type $s (struct))
        (func (result (ref null $s))
          unreachable
          (loop
            (br_on_non_null 1 (ref.null $s))
            drop)))
    `);

    compile(`
      (module
        (type $s (struct))
        (func
          unreachable
          (loop
            (br_on_null 0 (ref.null $s))
            drop)))
    `);

    compile(`
      (module
        (type $s (struct))
        (func
          unreachable
          (loop
            (br_on_cast 1 (ref null $s) (ref $s) (ref.null $s))
            drop)))
    `);

    compile(`
      (module
        (type $s (struct))
        (func
          unreachable
          (loop
            (br_on_cast_fail 1 (ref null $s) (ref $s) (ref.null $s))
            drop)))
    `);

    compile(`
      (module
        (type $s (struct))
        (func
          (block
            unreachable
            (block
              (br_on_cast 2 (ref null $s) (ref $s) (ref.null $s))
              drop))))
    `);

    assert.compileError(watToWasm(`
          (module
            (type $s (struct))
            (func
              unreachable
              (loop
                (br_on_null 2 (ref.null $s))
                drop)))
        `),
        "exceeds control stack size");

    assert.compileError(watToWasm(`
          (module
            (type $s (struct))
            (func
              unreachable
              (loop
                (br_on_cast 2 (ref null $s) (ref $s) (ref.null $s))
                drop)))
        `),
        "exceeds control stack size");

    assert.compileError(watToWasm(`
          (module
            (func
              unreachable
              (loop
                (br_on_cast 0 anyref externref (ref.null any))
                drop)))
        `),
        "target heaptype was not a subtype of source heaptype for br_on_cast");
}

testUnreachableBrOn();
