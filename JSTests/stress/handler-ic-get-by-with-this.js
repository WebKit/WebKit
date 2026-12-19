function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

const symOwn = Symbol("own");
const symProto = Symbol("proto");
const symGetter = Symbol("getter");
const symMissing = Symbol("missing");

class GrandParent {}
GrandParent.prototype.protoVal = 100;
GrandParent.prototype[symProto] = 200;

class Parent extends GrandParent {
    get computed() { return this.tag + 10; }
    get [symGetter]() { return this.tag + 20; }
}
Parent.prototype.ownVal = 30;
Parent.prototype[symOwn] = 40;

class Child extends Parent {
    constructor(tag) {
        super();
        this.tag = tag;
    }
    getIdOwn() { return super.ownVal; }
    getIdProto() { return super.protoVal; }
    getIdMiss() { return super.missing; }
    getIdGetter() { return super.computed; }
    getVal(k) { return super[k]; }
}
noInline(Child.prototype.getIdOwn);
noInline(Child.prototype.getIdProto);
noInline(Child.prototype.getIdMiss);
noInline(Child.prototype.getIdGetter);
noInline(Child.prototype.getVal);

const c1 = new Child(1);
const c2 = new Child(5);

for (let i = 0; i < testLoopCount; ++i) {
    const c = (i & 1) ? c1 : c2;
    shouldBe(c.getIdOwn(), 30);
    shouldBe(c.getIdProto(), 100);
    shouldBe(c.getIdMiss(), undefined);
    shouldBe(c.getIdGetter(), c.tag + 10);

    shouldBe(c.getVal("ownVal"), 30);
    shouldBe(c.getVal("protoVal"), 100);
    shouldBe(c.getVal("missing"), undefined);
    shouldBe(c.getVal("computed"), c.tag + 10);
    shouldBe(c.getVal(symOwn), 40);
    shouldBe(c.getVal(symProto), 200);
    shouldBe(c.getVal(symMissing), undefined);
    shouldBe(c.getVal(symGetter), c.tag + 20);
}

function makePolyProtoBase() {
    class GP {
        constructor() { this.x = 1; }
        get g() { return this.v + 1; }
    }
    GP.prototype.p = 7;
    return new GP;
}
for (let i = 0; i < 20; ++i)
    makePolyProtoBase();

class PolyDerived {
    constructor(v) { this.v = v; }
    loadP() { return super.p; }
    loadMiss() { return super.nope; }
    loadG() { return super.g; }
}
noInline(PolyDerived.prototype.loadP);
noInline(PolyDerived.prototype.loadMiss);
noInline(PolyDerived.prototype.loadG);

const polyBases = [];
for (let i = 0; i < 6; ++i)
    polyBases.push(makePolyProtoBase());

const polyDerived = new PolyDerived(10);
for (let i = 0; i < testLoopCount; ++i) {
    Object.setPrototypeOf(PolyDerived.prototype, polyBases[i % polyBases.length]);
    shouldBe(polyDerived.loadP(), 7);
    shouldBe(polyDerived.loadMiss(), undefined);
    shouldBe(polyDerived.loadG(), 11);
}

function getByVal(o, k) { return o[k]; }
noInline(getByVal);

function makeDirectArgs(a, b, c) { return arguments; }
function makeScopedArgs(a, b) {
    let capture = () => a;
    return arguments;
}

class ArrayDerived {
    superLenId() { return super.length; }
    superLenVal(k) { return super[k]; }
}
Object.setPrototypeOf(ArrayDerived.prototype, [1, 2, 3]);
noInline(ArrayDerived.prototype.superLenId);
noInline(ArrayDerived.prototype.superLenVal);

const arr = [1, 2, 3, 4];
const str = "hello";
const rope = ("abc" + "def").slice(0);
const directArgs = makeDirectArgs(1, 2, 3);
const scopedArgs = makeScopedArgs(1, 2);
const re = /abc/g;
re.lastIndex = 3;

class DirectArgsDerived {
    superLenId() { return super.length; }
    superLenVal(k) { return super[k]; }
}
Object.setPrototypeOf(DirectArgsDerived.prototype, directArgs);
noInline(DirectArgsDerived.prototype.superLenId);
noInline(DirectArgsDerived.prototype.superLenVal);

class ScopedArgsDerived {
    superLenId() { return super.length; }
    superLenVal(k) { return super[k]; }
}
Object.setPrototypeOf(ScopedArgsDerived.prototype, scopedArgs);
noInline(ScopedArgsDerived.prototype.superLenId);
noInline(ScopedArgsDerived.prototype.superLenVal);

class RegExpDerived {
    superLastIndexId() { return super.lastIndex; }
    superLastIndexVal(k) { return super[k]; }
}
Object.setPrototypeOf(RegExpDerived.prototype, re);
noInline(RegExpDerived.prototype.superLastIndexId);
noInline(RegExpDerived.prototype.superLastIndexVal);

const arrDerived = new ArrayDerived;
const directArgsDerived = new DirectArgsDerived;
const scopedArgsDerived = new ScopedArgsDerived;
const reDerived = new RegExpDerived;
const lengthRope = ("len" + "gth");

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(getByVal(arr, "length"), 4);
    shouldBe(getByVal(arr, lengthRope), 4);
    shouldBe(getByVal(arr, 0), 1);
    shouldBe(getByVal(str, "length"), 5);
    shouldBe(getByVal(rope, "length"), 6);
    shouldBe(getByVal(directArgs, "length"), 3);
    shouldBe(getByVal(scopedArgs, "length"), 2);
    shouldBe(getByVal(re, "lastIndex"), 3);
    shouldBe(arrDerived.superLenId(), 3);
    shouldBe(arrDerived.superLenVal("length"), 3);
    shouldBe(directArgsDerived.superLenId(), 3);
    shouldBe(directArgsDerived.superLenVal("length"), 3);
    shouldBe(scopedArgsDerived.superLenId(), 2);
    shouldBe(scopedArgsDerived.superLenVal("length"), 2);
    shouldBe(reDerived.superLastIndexId(), 3);
    shouldBe(reDerived.superLastIndexVal("lastIndex"), 3);
}

shouldBe(arrDerived.superLenVal(0), 1);
shouldBe(directArgsDerived.superLenVal(0), 1);
shouldBe(scopedArgsDerived.superLenVal(0), 1);
shouldBe(reDerived.superLastIndexVal("missing"), undefined);

const megaProtos = [];
for (let i = 0; i < 20; ++i) {
    const o = { shared: i };
    o["unique" + i] = i;
    megaProtos.push(o);
}
class MegaChild {
    getShared() { return super.shared; }
    getSharedVal(k) { return super[k]; }
}
noInline(MegaChild.prototype.getShared);
noInline(MegaChild.prototype.getSharedVal);

for (let i = 0; i < testLoopCount; ++i) {
    const idx = i % megaProtos.length;
    Object.setPrototypeOf(MegaChild.prototype, megaProtos[idx]);
    const inst = new MegaChild;
    shouldBe(inst.getShared(), idx);
    shouldBe(inst.getSharedVal("shared"), idx);
}
