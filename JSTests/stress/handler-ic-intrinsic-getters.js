function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

function shouldThrowTypeError(fn) {
    let threw = false;
    try {
        fn();
    } catch (e) {
        threw = e instanceof TypeError;
    }
    if (!threw)
        throw new Error("Expected TypeError");
}

function getLen(ta) { return ta.length; }
function getByteLen(ta) { return ta.byteLength; }
function getByteOff(ta) { return ta.byteOffset; }
function getBuf(ta) { return ta.buffer; }
function getDVByteLen(dv) { return dv.byteLength; }
function getProto(o) { return o.__proto__; }
function getSpecies(c) { return c[Symbol.species]; }
function getSetSize(s) { return s.size; }
function getMapSize(m) { return m.size; }
function getREFlags(r) {
    return (r.hasIndices ? 1 : 0)
        | (r.global ? 2 : 0)
        | (r.ignoreCase ? 4 : 0)
        | (r.multiline ? 8 : 0)
        | (r.dotAll ? 16 : 0)
        | (r.unicode ? 32 : 0)
        | (r.unicodeSets ? 64 : 0)
        | (r.sticky ? 128 : 0);
}

noInline(getLen);
noInline(getByteLen);
noInline(getByteOff);
noInline(getBuf);
noInline(getDVByteLen);
noInline(getProto);
noInline(getSpecies);
noInline(getSetSize);
noInline(getMapSize);
noInline(getREFlags);

const buf = new ArrayBuffer(64);
const u8 = new Uint8Array(buf, 4, 8);
const u16 = new Uint16Array(buf, 8, 6);
const i32 = new Int32Array(buf, 16, 4);
const f64 = new Float64Array(buf, 24, 3);
const dv = new DataView(buf, 8, 20);

const emptySet = new Set;
const fullSet = new Set([1, 2, 3]);
const emptyMap = new Map;
const fullMap = new Map([["a", 1], ["b", 2]]);

const reNone = /a/;
const reAllU = /a/dgimsuy;
const reV = /a/v;

const protoObj = { p: 1 };
const monoObj = Object.create(protoObj);

const protoDescriptor = Object.getOwnPropertyDescriptor(Object.prototype, "__proto__");
const nullProtoObj = Object.create(null);
Object.defineProperty(nullProtoObj, "__proto__", protoDescriptor);
function makePolyProtoWithOwnProtoAccessor() {
    class C {
        constructor() { this.x = 1; }
    }
    const o = new C;
    Object.defineProperty(o, "__proto__", protoDescriptor);
    return o;
}
for (let i = 0; i < 20; ++i)
    makePolyProtoWithOwnProtoAccessor();
const polyObj = makePolyProtoWithOwnProtoAccessor();

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(getLen(u8), 8);
    shouldBe(getLen(u16), 6);
    shouldBe(getLen(i32), 4);
    shouldBe(getLen(f64), 3);

    shouldBe(getByteLen(u8), 8);
    shouldBe(getByteLen(u16), 12);
    shouldBe(getByteLen(i32), 16);
    shouldBe(getByteLen(f64), 24);

    shouldBe(getByteOff(u8), 4);
    shouldBe(getByteOff(u16), 8);
    shouldBe(getByteOff(i32), 16);
    shouldBe(getByteOff(f64), 24);

    shouldBe(getBuf(u8), buf);
    const freshTA = new Uint8Array(4);
    shouldBe(getBuf(freshTA).byteLength, 4);
    shouldBe(getBuf(freshTA), freshTA.buffer);

    shouldBe(getDVByteLen(dv), 20);

    shouldBe(getProto(monoObj), protoObj);
    shouldBe(getProto(nullProtoObj), null);
    shouldBe(getProto(polyObj), Object.getPrototypeOf(polyObj));

    shouldBe(getSpecies(Array), Array);
    shouldBe(getSpecies(Promise), Promise);

    shouldBe(getSetSize(emptySet), 0);
    shouldBe(getSetSize(fullSet), 3);
    shouldBe(getMapSize(emptyMap), 0);
    shouldBe(getMapSize(fullMap), 2);

    shouldBe(getREFlags(reNone), 0);
    shouldBe(getREFlags(reAllU), 1 | 2 | 4 | 8 | 16 | 32 | 128);
    shouldBe(getREFlags(reV), 64);
}

const detachable = new ArrayBuffer(16);
const detachedDV = new DataView(detachable);
shouldBe(getDVByteLen(detachedDV), 16);
transferArrayBuffer(detachable);
shouldThrowTypeError(() => getDVByteLen(detachedDV));

{
    const set = new Set([1, 2, 3, 4]);
    function readSize(s) { return s.size; }
    noInline(readSize);
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(readSize(set), 4);
    const desc = Object.getOwnPropertyDescriptor(Set.prototype, "size");
    Object.defineProperty(Set.prototype, "size", {
        get() { return 999; },
        configurable: true,
    });
    try {
        shouldBe(readSize(set), 999);
    } finally {
        Object.defineProperty(Set.prototype, "size", desc);
    }
    shouldBe(readSize(set), 4);
}
