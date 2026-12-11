import * as assert from "../assert.js";
import { instantiate } from "./wast-wrapper.js";

function throwsType(fn) {
    try {
        fn();
    } catch (e) {
        if (e instanceof TypeError)
            return;
        throw e;
    }
    throw new Error("did not throw");
}

let m = await instantiate(`
  (module
    (type $a (sub (array (mut i8))))
    (type $b (sub $a (array (mut i8))))
    (type $c (sub $a (array (mut i8))))
    (type $d (sub $b (array (mut i8))))
    (type $t0 (sub (array (mut i8))))
    (type $t1 (sub $t0 (array (mut i8))))
    (type $t2 (sub $t1 (array (mut i8))))
    (type $t3 (sub $t2 (array (mut i8))))
    (type $t4 (sub $t3 (array (mut i8))))
    (type $t5 (sub $t4 (array (mut i8))))
    (type $t6 (sub $t5 (array (mut i8))))
    (type $t7 (sub $t6 (array (mut i8))))
    (type $other (sub (array (mut i32))))
    (type $s (struct (field (mut i32))))
    (func (export "make") (param i32) (result (ref $a))
      (array.new $a (i32.const 7) (local.get 0)))
    (func (export "makeSub") (param i32) (result (ref $b))
      (array.new $b (i32.const 3) (local.get 0)))
    (func (export "makeSibling") (param i32) (result (ref $c))
      (array.new $c (i32.const 1) (local.get 0)))
    (func (export "makeGrand") (param i32) (result (ref $d))
      (array.new $d (i32.const 2) (local.get 0)))
    (func (export "makeT5") (result (ref $t5))
      (array.new $t5 (i32.const 1) (i32.const 1)))
    (func (export "makeT6") (result (ref $t6))
      (array.new $t6 (i32.const 1) (i32.const 1)))
    (func (export "makeT7") (result (ref $t7))
      (array.new $t7 (i32.const 1) (i32.const 1)))
    (func (export "makeOther") (result (ref $other))
      (array.new $other (i32.const 1) (i32.const 1)))
    (func (export "makeStruct") (result (ref $s))
      (struct.new $s (i32.const 5)))
    (func (export "set") (param (ref $a) i32 i32)
      (array.set $a (local.get 0) (local.get 1) (local.get 2)))
    (func (export "setB") (param (ref $b) i32 i32)
      (array.set $b (local.get 0) (local.get 1) (local.get 2)))
    (func (export "get") (param (ref $a) i32) (result i32)
      (array.get_u $a (local.get 0) (local.get 1)))
    (func (export "use0") (param (ref $t0)) (result i32)
      (array.get_u $t0 (local.get 0) (i32.const 0)))
    (func (export "use6") (param (ref $t6)) (result i32)
      (array.get_u $t6 (local.get 0) (i32.const 0)))
    (func (export "isNull") (param (ref null $a)) (result i32)
      (ref.is_null (local.get 0)))
    (func (export "structGet") (param (ref $s)) (result i32)
      (struct.get $s 0 (local.get 0))))
`);

let array = m.exports.make(8);
let sub = m.exports.makeSub(8);
for (let i = 0; i < 10000; i++)
    m.exports.set(array, i & 7, i & 255);
m.exports.set(array, 1, 9);
assert.eq(m.exports.get(array, 1), 9);
m.exports.set(sub, 2, 4);
assert.eq(m.exports.get(sub, 2), 4);
let sibling = m.exports.makeSibling(4);
m.exports.set(sibling, 0, 6);
assert.eq(m.exports.get(sibling, 0), 6);
let grand = m.exports.makeGrand(4);
m.exports.set(grand, 0, 8);
assert.eq(m.exports.get(grand, 0), 8);
m.exports.setB(sub, 1, 9);
m.exports.setB(grand, 1, 2);
assert.eq(m.exports.use6(m.exports.makeT6()), 1);
assert.eq(m.exports.use6(m.exports.makeT7()), 1);
assert.eq(m.exports.use0(m.exports.makeT7()), 1);
assert.eq(m.exports.isNull(null), 1);
assert.eq(m.exports.isNull(array), 0);
assert.eq(m.exports.structGet(m.exports.makeStruct()), 5);

throwsType(() => m.exports.set(null, 0, 1));
throwsType(() => m.exports.set({}, 0, 1));
throwsType(() => m.exports.set(m.exports.makeStruct(), 0, 1));
throwsType(() => m.exports.set(m.exports.makeOther(), 0, 1));
throwsType(() => m.exports.setB(array, 0, 1));
throwsType(() => m.exports.use6(m.exports.makeT5()));
throwsType(() => m.exports.structGet(array));
