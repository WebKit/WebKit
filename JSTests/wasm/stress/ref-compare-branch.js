import * as assert from "../assert.js";
import { instantiate } from "../gc/wast-wrapper.js";

// ref.is_null and ref.eq feeding br_if and if directly.

function testRefIsNull() {
  const m = instantiate(`
    (module
      (func (export "brIf") (param externref) (result i32)
        (block
          (br_if 0 (ref.is_null (local.get 0)))
          (return (i32.const 1)))
        (i32.const 2))
      (func (export "brIfValue") (param externref i32) (result i32)
        (block (result i32)
          (local.get 1)
          (br_if 0 (ref.is_null (local.get 0)))
          (drop)
          (i32.const -1)))
      (func (export "if") (param externref) (result i32)
        (if (result i32) (ref.is_null (local.get 0))
          (then (i32.const 2))
          (else (i32.const 1))))
      (func (export "ifNoElse") (param externref) (result i32)
        (local i32)
        (local.set 1 (i32.const 1))
        (if (ref.is_null (local.get 0))
          (then (local.set 1 (i32.const 2))))
        (local.get 1))
      (func (export "constBrIf") (result i32)
        (block
          (br_if 0 (ref.is_null (ref.null extern)))
          (return (i32.const 1)))
        (i32.const 2))
      (func (export "constIf") (result i32)
        (if (result i32) (ref.is_null (ref.null extern))
          (then (i32.const 2))
          (else (i32.const 1))))
      (func (export "loop") (param externref i32) (result i32)
        (local i32)
        (block
          (loop
            (local.set 2 (i32.add (local.get 2) (i32.const 1)))
            (local.set 1 (i32.sub (local.get 1) (i32.const 1)))
            (br_if 1 (ref.is_null (local.get 0)))
            (br_if 0 (local.get 1))))
        (local.get 2))
    )
  `);

  const { brIf, brIfValue, ifNoElse, constBrIf, constIf, loop } = m.exports;
  const isNullIf = m.exports.if;
  for (let i = 0; i < wasmTestLoopCount; ++i) {
    for (const [value, expected] of [[null, 2], [undefined, 1], [0, 1], [{ }, 1], ["null", 1], [2, 1]]) {
      assert.eq(brIf(value), expected);
      assert.eq(isNullIf(value), expected);
      assert.eq(ifNoElse(value), expected);
      assert.eq(brIfValue(value, 42), expected === 2 ? 42 : -1);
    }
    assert.eq(constBrIf(), 2);
    assert.eq(constIf(), 2);
    assert.eq(loop(null, 5), 1);
    assert.eq(loop({ }, 5), 5);
  }
}

function testRefEq() {
  const m = instantiate(`
    (module
      (type $s (struct (field i32)))
      (func (export "make") (param i32) (result (ref $s))
        (struct.new $s (local.get 0)))
      (func (export "brIf") (param eqref eqref) (result i32)
        (block
          (br_if 0 (ref.eq (local.get 0) (local.get 1)))
          (return (i32.const 1)))
        (i32.const 2))
      (func (export "brIfValue") (param eqref eqref i32) (result i32)
        (block (result i32)
          (local.get 2)
          (br_if 0 (ref.eq (local.get 0) (local.get 1)))
          (drop)
          (i32.const -1)))
      (func (export "if") (param eqref eqref) (result i32)
        (if (result i32) (ref.eq (local.get 0) (local.get 1))
          (then (i32.const 2))
          (else (i32.const 1))))
      (func (export "nullOnRight") (param eqref) (result i32)
        (if (result i32) (ref.eq (local.get 0) (ref.null eq))
          (then (i32.const 2))
          (else (i32.const 1))))
      (func (export "nullOnLeft") (param eqref) (result i32)
        (block
          (br_if 0 (ref.eq (ref.null eq) (local.get 0)))
          (return (i32.const 1)))
        (i32.const 2))
      (func (export "bothNull") (result i32)
        (if (result i32) (ref.eq (ref.null eq) (ref.null none))
          (then (i32.const 2))
          (else (i32.const 1))))
      (func (export "i31") (param i32 i32) (result i32)
        (block
          (br_if 0 (ref.eq (ref.i31 (local.get 0)) (ref.i31 (local.get 1))))
          (return (i32.const 1)))
        (i32.const 2))
    )
  `);

  const { make, brIf, brIfValue, nullOnRight, nullOnLeft, bothNull, i31 } = m.exports;
  const refEqIf = m.exports.if;
  const a = make(1);
  const b = make(1);
  for (let i = 0; i < wasmTestLoopCount; ++i) {
    for (const [left, right, expected] of [[a, a, 2], [a, b, 1], [b, a, 1], [null, null, 2], [a, null, 1], [null, b, 1], [7, 7, 2], [7, 8, 1], [7, a, 1]]) {
      assert.eq(brIf(left, right), expected);
      assert.eq(refEqIf(left, right), expected);
      assert.eq(brIfValue(left, right, 42), expected === 2 ? 42 : -1);
    }
    assert.eq(nullOnRight(null), 2);
    assert.eq(nullOnRight(a), 1);
    assert.eq(nullOnRight(0), 1);
    assert.eq(nullOnLeft(null), 2);
    assert.eq(nullOnLeft(a), 1);
    assert.eq(bothNull(), 2);
    assert.eq(i31(5, 5), 2);
    assert.eq(i31(5, 6), 1);
  }
}

testRefIsNull();
testRefEq();
