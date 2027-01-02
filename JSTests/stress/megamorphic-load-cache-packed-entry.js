function shouldBe(actual, expected, msg) {
    if (actual !== expected)
        throw new Error((msg ? msg + ': ' : '') + 'bad value: ' + actual + ' expected: ' + expected);
}

function readProp(o) {
    return o.target;
}
noInline(readProp);

function readDynamic(o, k) {
    return o[k];
}
noInline(readDynamic);

function readGetter(o) {
    return o.acc;
}
noInline(readGetter);

// Create >24 distinct structures mixing inline offsets, out-of-line offsets,
// prototype hits, misses, and getters to exercise primary + secondary megamorphic
// cache entries and inline-vs-out-of-line branchless loads.
const proto = { target: "proto-hit" };
Object.defineProperty(proto, "acc", {
    get() { return this.tag; }
});

const objects = [];
for (let s = 0; s < 24; ++s) {
    let obj;
    if (s % 4 === 0) {
        // Inline own property.
        obj = {};
        for (let p = 0; p < (s % 3); ++p)
            obj["a" + s + "_" + p] = p;
        obj.target = "inline-" + s;
        obj.tag = s;
        Object.setPrototypeOf(obj, proto);
    } else if (s % 4 === 1) {
        // Out-of-line own property (more than inline capacity).
        obj = {};
        for (let p = 0; p < 12; ++p)
            obj["b" + s + "_" + p] = p;
        obj.target = "ool-" + s;
        obj.tag = s;
        Object.setPrototypeOf(obj, proto);
    } else if (s % 4 === 2) {
        // Prototype hit.
        obj = Object.create(proto);
        obj["c" + s] = s;
        obj.tag = s;
    } else {
        // Property miss (null prototype).
        obj = Object.create(null);
        obj["d" + s] = s;
        obj.tag = s;
    }
    objects.push({ obj, kind: s % 4, id: s });
}

// Poly-proto objects sharing a prototype chain with distinct shapes.
function makePolyProto(i) {
    class Base {
        get polyProp() { return this.tag; }
    }
    class Sub extends Base {}
    const inst = new Sub();
    inst["p" + i] = i;
    inst.target = "poly-" + i;
    inst.tag = 100 + i;
    return inst;
}
for (let i = 0; i < 6; ++i)
    objects.push({ obj: makePolyProto(i), kind: 4, id: i });

const keys = ["target", "missingKey", "tag"];

for (let i = 0; i < testLoopCount; ++i) {
    const entry = objects[i % objects.length];
    const expected = entry.kind === 0 ? "inline-" + entry.id
        : entry.kind === 1 ? "ool-" + entry.id
        : entry.kind === 2 ? "proto-hit"
        : entry.kind === 3 ? undefined
        : "poly-" + entry.id;

    shouldBe(readProp(entry.obj), expected, "readProp " + entry.id);
    shouldBe(readDynamic(entry.obj, keys[0]), expected, "readDynamic target " + entry.id);
    shouldBe(readDynamic(entry.obj, keys[1]), undefined, "readDynamic miss " + entry.id);
    if (entry.kind < 3)
        shouldBe(readGetter(entry.obj), entry.id, "readGetter " + entry.id);

    // Bump megamorphic cache epoch by changing proto's structure (delete + re-add),
    // exercising the stale-epoch -> secondary -> slow-path transition.
    if (i === (testLoopCount >> 1)) {
        delete proto.target;
        for (const e of objects) {
            if (e.kind === 2)
                shouldBe(readProp(e.obj), undefined, "after proto delete epoch bump");
            else if (e.kind === 0)
                shouldBe(readProp(e.obj), "inline-" + e.id, "own inline after epoch bump");
            else if (e.kind === 1)
                shouldBe(readProp(e.obj), "ool-" + e.id, "own ool after epoch bump");
        }
        proto.target = "proto-hit";
        for (const e of objects) {
            if (e.kind === 2)
                shouldBe(readProp(e.obj), "proto-hit", "after proto re-add epoch bump");
        }
    }
}

// Inline-offset non-own prototype holder accessed through bases that transition to out-of-line
// shapes (and vice versa: OOL prototype holder accessed through inline bases).
const inlineProto = { target: "inline-proto-hit", pad: 1 };
const oolProto = {};
for (let p = 0; p < 12; ++p)
    oolProto["op" + p] = p;
oolProto.target = "ool-proto-hit";

const holderMixBases = [];
for (let s = 0; s < 20; ++s) {
    const o = Object.create(s % 2 === 0 ? inlineProto : oolProto);
    o["m" + s] = s;
    holderMixBases.push({ obj: o, isInlineProto: s % 2 === 0, id: s });
}

for (let i = 0; i < testLoopCount; ++i) {
    const entry = holderMixBases[i % holderMixBases.length];
    shouldBe(readProp(entry.obj), entry.isInlineProto ? "inline-proto-hit" : "ool-proto-hit", "holderMix " + entry.id);
    shouldBe(readDynamic(entry.obj, "target"), entry.isInlineProto ? "inline-proto-hit" : "ool-proto-hit", "holderMix dynamic " + entry.id);
    if (i === (testLoopCount >> 1)) {
        for (const e of holderMixBases) {
            if (e.isInlineProto) {
                for (let p = 0; p < 12; ++p)
                    e.obj["grow" + e.id + "_" + p] = p;
            }
        }
    }
}

// Exercise int16_t extreme encodedOffset (INT16_MIN == -32768 at MegamorphicCache::maxOffset)
// and one slot past maxOffset (uncached slow path) for arithmetic right-shift sign extension.
const bigLoadObj = {};
for (let p = 0; p < 32768; ++p)
    bigLoadObj["bp" + p] = p;
bigLoadObj.target = "at-int16-min";
bigLoadObj.pastMax = "past-int16-min";

function readPastMax(o) {
    return o.pastMax;
}
noInline(readPastMax);

const bigProbeObjs = [bigLoadObj];
for (let s = 0; s < 20; ++s) {
    const o = {};
    o["bp_s" + s] = s;
    o.target = "small-" + s;
    o.pastMax = "small-past-" + s;
    bigProbeObjs.push(o);
}

for (let i = 0; i < testLoopCount; ++i) {
    const idx = i % bigProbeObjs.length;
    const o = bigProbeObjs[idx];
    shouldBe(readProp(o), idx === 0 ? "at-int16-min" : "small-" + (idx - 1), "int16 min load");
    shouldBe(readDynamic(o, "target"), idx === 0 ? "at-int16-min" : "small-" + (idx - 1), "int16 min dynamic load");
    shouldBe(readPastMax(o), idx === 0 ? "past-int16-min" : "small-past-" + (idx - 1), "past maxOffset load");
}

// String base through megamorphic GetById.
shouldBe(readProp("hello"), undefined, "string base miss");
String.prototype.target = "str-proto";
shouldBe(readProp("hello"), "str-proto", "string base hit");
delete String.prototype.target;
shouldBe(readProp("hello"), undefined, "string base after delete");

// Megamorphic Has (in) by id and dynamic key.
function hasProp(o) {
    return "target" in o;
}
noInline(hasProp);

function hasDynamic(o, k) {
    return k in o;
}
noInline(hasDynamic);

for (let i = 0; i < testLoopCount; ++i) {
    const entry = objects[i % objects.length];
    const expectedHas = entry.kind !== 3;
    shouldBe(hasProp(entry.obj), expectedHas, "hasProp " + entry.id);
    shouldBe(hasDynamic(entry.obj, keys[0]), expectedHas, "hasDynamic target " + entry.id);
    shouldBe(hasDynamic(entry.obj, keys[1]), false, "hasDynamic miss " + entry.id);
}

// Megamorphic Store (replace inline, replace OOL, non-reallocating transition, reallocating transition).
function writeProp(o, v) {
    o.slot = v;
}
noInline(writeProp);

function writeDynamic(o, k, v) {
    o[k] = v;
}
noInline(writeDynamic);

const storeObjects = [];
for (let s = 0; s < 24; ++s) {
    const obj = {};
    const count = (s % 2 === 0) ? (s % 3) : 12;
    for (let p = 0; p < count; ++p)
        obj["w" + s + "_" + p] = p;
    obj.slot = 0;
    storeObjects.push(obj);
}
const bigStoreObj = {};
for (let p = 0; p < 32768; ++p)
    bigStoreObj["bs" + p] = p;
bigStoreObj.slot = 0;
storeObjects.push(bigStoreObj);

for (let i = 0; i < testLoopCount; ++i) {
    const obj = storeObjects[i % storeObjects.length];
    writeProp(obj, i);
    shouldBe(obj.slot, i, "writeProp replace");
    writeDynamic(obj, "slot", i + 1);
    shouldBe(obj.slot, i + 1, "writeDynamic replace");
}

// Transitions (both inline non-reallocating and OOL reallocating).
for (let i = 0; i < Math.min(testLoopCount, 2000); ++i) {
    const s = i % 24;
    const obj = {};
    const count = (s % 2 === 0) ? (s % 3) : (6 + (s % 4));
    for (let p = 0; p < count; ++p)
        obj["t" + s + "_" + p] = p;
    writeProp(obj, i);
    shouldBe(obj.slot, i, "writeProp transition " + s);
}

// Megamorphic private field load across >16 distinct shapes (inline and OOL).
class PrivateBox {
    #secret;
    constructor(s) {
        for (let p = 0; p < (s % 2 === 0 ? (s % 3) : 10); ++p)
            this["x" + s + "_" + p] = p;
        this.#secret = "priv-" + s;
    }
    static read(o) {
        return o.#secret;
    }
}
noInline(PrivateBox.read);

const privObjects = [];
for (let s = 0; s < 20; ++s)
    privObjects.push({ obj: new PrivateBox(s), id: s });

for (let i = 0; i < testLoopCount; ++i) {
    const entry = privObjects[i % privObjects.length];
    shouldBe(PrivateBox.read(entry.obj), "priv-" + entry.id, "private load " + entry.id);
}
