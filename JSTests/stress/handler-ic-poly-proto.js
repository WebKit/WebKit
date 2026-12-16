function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

const symbol = Symbol("symbol");
const symData = Symbol("symData");
const missingSymbol = Symbol("missing");
let setterValue;

function makeFactory() {
    class C {
        constructor() {
            this.own = 1;
        }
        get getter() { return this.own + 41; }
        set setter(value) { setterValue = value; }
        get [symbol]() { return this.own + 42; }
    }
    C.prototype.protoField = 42;
    C.prototype[symData] = 44;
    return C;
}

function makePolyProtoObject() {
    const C = makeFactory();
    return new C;
}
for (let i = 0; i < 20; ++i)
    makePolyProtoObject();

const objects = [];
for (let i = 0; i < 8; ++i)
    objects.push(makePolyProtoObject());

function getProtoField(o) { return o.protoField; }
function getMissing(o) { return o.missing; }
function getGetter(o) { return o.getter; }
function getByValString(o, key) { return o[key]; }
function inById(o) { return "protoField" in o; }
function inByIdMiss(o) { return "missing" in o; }
function inByVal(o, key) { return key in o; }
function strictSet(o, value) { "use strict"; o.setter = value; }
function sloppySet(o, value) { o.setter = value; }
function addProperty(o, value) { o.added = value; }
noInline(getProtoField);
noInline(getMissing);
noInline(getGetter);
noInline(getByValString);
noInline(inById);
noInline(inByIdMiss);
noInline(inByVal);
noInline(strictSet);
noInline(sloppySet);
noInline(addProperty);

for (let i = 0; i < testLoopCount; ++i) {
    const o = objects[i % objects.length];
    shouldBe(getProtoField(o), 42);
    shouldBe(getMissing(o), undefined);
    shouldBe(getGetter(o), 42);
    shouldBe(getByValString(o, "protoField"), 42);
    shouldBe(getByValString(o, "missing"), undefined);
    shouldBe(getByValString(o, "getter"), 42);
    shouldBe(getByValString(o, symbol), 43);
    shouldBe(getByValString(o, symData), 44);
    shouldBe(getByValString(o, missingSymbol), undefined);
    shouldBe(inById(o), true);
    shouldBe(inByIdMiss(o), false);
    shouldBe(inByVal(o, "protoField"), true);
    shouldBe(inByVal(o, "missing"), false);
    shouldBe(inByVal(o, symbol), true);
    shouldBe(inByVal(o, missingSymbol), false);
    strictSet(o, i);
    shouldBe(setterValue, i);
    sloppySet(o, i + 1);
    shouldBe(setterValue, i + 1);

    const fresh = makePolyProtoObject();
    addProperty(fresh, i);
    shouldBe(fresh.added, i);
    shouldBe(Object.hasOwn(fresh, "added"), true);
}

for (let i = 0; i < 100; ++i) {
    const o = makePolyProtoObject();
    Object.setPrototypeOf(Object.getPrototypeOf(o), { missing: i, __proto__: Object.prototype });
    shouldBe(getMissing(o), i);
    shouldBe(getByValString(o, "missing"), i);
    shouldBe(inByIdMiss(o), true);
    shouldBe(inByVal(o, "missing"), true);
}

for (let i = 0; i < 100; ++i) {
    const o = makePolyProtoObject();
    Object.setPrototypeOf(o, { protoField: i, get getter() { return -i; }, set setter(value) { setterValue = -value; } });
    shouldBe(getProtoField(o), i);
    shouldBe(getGetter(o), -i);
    shouldBe(getByValString(o, "protoField"), i);
    shouldBe(inById(o), true);
    strictSet(o, i);
    shouldBe(setterValue, -i);
}

for (let i = 0; i < 100; ++i) {
    const o = makePolyProtoObject();
    let called = false;
    Object.defineProperty(Object.getPrototypeOf(o), "added", { set(value) { called = value; }, configurable: true });
    addProperty(o, i + 1);
    shouldBe(called, i + 1);
    shouldBe(Object.hasOwn(o, "added"), false);
}

{
    const nullPrototypeObjects = [];
    for (let i = 0; i < 8; ++i) {
        const o = makePolyProtoObject();
        Object.setPrototypeOf(o, null);
        nullPrototypeObjects.push(o);
    }

    function getMissingFromNullPrototype(o) { return o.missing; }
    function getByValMissingFromNullPrototype(o, key) { return o[key]; }
    function inMissingFromNullPrototype(o) { return "missing" in o; }
    function inByValMissingFromNullPrototype(o, key) { return key in o; }
    function addToNullPrototype(o, value) { o.added = value; }
    noInline(getMissingFromNullPrototype);
    noInline(getByValMissingFromNullPrototype);
    noInline(inMissingFromNullPrototype);
    noInline(inByValMissingFromNullPrototype);
    noInline(addToNullPrototype);

    for (let i = 0; i < testLoopCount; ++i) {
        const o = nullPrototypeObjects[i % nullPrototypeObjects.length];
        shouldBe(getMissingFromNullPrototype(o), undefined);
        shouldBe(getByValMissingFromNullPrototype(o, "missing"), undefined);
        shouldBe(inMissingFromNullPrototype(o), false);
        shouldBe(inByValMissingFromNullPrototype(o, "missing"), false);
        const fresh = makePolyProtoObject();
        Object.setPrototypeOf(fresh, null);
        addToNullPrototype(fresh, i);
        shouldBe(fresh.added, i);
    }

    for (let i = 0; i < 100; ++i) {
        const o = makePolyProtoObject();
        Object.setPrototypeOf(o, null);
        Object.setPrototypeOf(o, { missing: i, set added(value) { setterValue = value; } });
        shouldBe(getMissingFromNullPrototype(o), i);
        shouldBe(getByValMissingFromNullPrototype(o, "missing"), i);
        shouldBe(inMissingFromNullPrototype(o), true);
        shouldBe(inByValMissingFromNullPrototype(o, "missing"), true);
        addToNullPrototype(o, -i);
        shouldBe(setterValue, -i);
        shouldBe(Object.hasOwn(o, "added"), false);
    }
}

const symAdded = Symbol("symAdded");

function makeGrowingObject(count, withIndexed) {
    const o = makePolyProtoObject();
    if (withIndexed)
        o[0] = 0;
    for (let i = 0; i < count; ++i)
        o["p" + i] = i;
    return o;
}
for (const count of [0, 2, 4, 5, 6, 10, 20]) {
    for (const withIndexed of [false, true]) {
        const addById = new Function("o", "v", "'use strict'; o.added = v;");
        const addByValStr = new Function("o", "k", "v", "'use strict'; o[k] = v;");
        const addByValSym = new Function("o", "k", "v", "'use strict'; o[k] = v;");
        noInline(addById);
        noInline(addByValStr);
        noInline(addByValSym);
        for (let i = 0; i < 200; ++i) {
            const o = makeGrowingObject(count, withIndexed);
            addById(o, i);
            shouldBe(o.added, i);
            for (let j = 0; j < count; ++j)
                shouldBe(o["p" + j], j);
            if (withIndexed)
                shouldBe(o[0], 0);

            const o2 = makeGrowingObject(count, withIndexed);
            addByValStr(o2, "addedByVal", i);
            shouldBe(o2.addedByVal, i);

            const o3 = makeGrowingObject(count, withIndexed);
            addByValSym(o3, symAdded, i + 1);
            shouldBe(o3[symAdded], i + 1);
        }
    }
}

function addPropertyByVal(o, key, value) { "use strict"; o[key] = value; }
function addPropertyByValSym(o, key, value) { "use strict"; o[key] = value; }
function addPropertyByValOutOfLine(o, key, value) { "use strict"; o[key] = value; }
function addPropertyByValSymOutOfLine(o, key, value) { "use strict"; o[key] = value; }
noInline(addPropertyByVal);
noInline(addPropertyByValSym);
noInline(addPropertyByValOutOfLine);
noInline(addPropertyByValSymOutOfLine);

const transitionFactories = [];
for (let i = 0; i < 8; ++i)
    transitionFactories.push(makeFactory());

function makeGrowingObjectFromFactory(C, count, withIndexed) {
    const o = new C;
    if (withIndexed)
        o[0] = 0;
    for (let i = 0; i < count; ++i)
        o["p" + i] = i;
    return o;
}

for (let i = 0; i < testLoopCount; ++i) {
    const C = transitionFactories[i % transitionFactories.length];

    const o1 = new C;
    addPropertyByVal(o1, "addedByVal", i);
    shouldBe(o1.addedByVal, i);
    shouldBe(Object.hasOwn(o1, "addedByVal"), true);

    const o2 = new C;
    addPropertyByValSym(o2, symAdded, i);
    shouldBe(o2[symAdded], i);
    shouldBe(Object.hasOwn(o2, symAdded), true);

    const o3 = makeGrowingObjectFromFactory(C, 2, true);
    addPropertyByValOutOfLine(o3, "addedByVal", i);
    shouldBe(o3.addedByVal, i);
    shouldBe(o3[0], 0);
    shouldBe(Object.hasOwn(o3, "addedByVal"), true);

    const o4 = makeGrowingObjectFromFactory(C, 2, true);
    addPropertyByValSymOutOfLine(o4, symAdded, i);
    shouldBe(o4[symAdded], i);
    shouldBe(o4[0], 0);
    shouldBe(Object.hasOwn(o4, symAdded), true);
}

for (let i = 0; i < 100; ++i) {
    const o1 = makePolyProtoObject();
    let called1 = false;
    Object.defineProperty(Object.getPrototypeOf(o1), "addedByVal", { set(value) { called1 = value; }, configurable: true });
    addPropertyByVal(o1, "addedByVal", i + 1);
    shouldBe(called1, i + 1);
    shouldBe(Object.hasOwn(o1, "addedByVal"), false);

    const o2 = makePolyProtoObject();
    let called2 = false;
    Object.defineProperty(Object.getPrototypeOf(o2), symAdded, { set(value) { called2 = value; }, configurable: true });
    addPropertyByValSym(o2, symAdded, i + 2);
    shouldBe(called2, i + 2);
    shouldBe(Object.hasOwn(o2, symAdded), false);

    const o3 = makeGrowingObject(2, true);
    let called3 = false;
    Object.defineProperty(Object.getPrototypeOf(o3), "addedByVal", { set(value) { called3 = value; }, configurable: true });
    addPropertyByValOutOfLine(o3, "addedByVal", i + 3);
    shouldBe(called3, i + 3);
    shouldBe(Object.hasOwn(o3, "addedByVal"), false);

    const o4 = makeGrowingObject(2, true);
    let called4 = false;
    Object.defineProperty(Object.getPrototypeOf(o4), symAdded, { set(value) { called4 = value; }, configurable: true });
    addPropertyByValSymOutOfLine(o4, symAdded, i + 4);
    shouldBe(called4, i + 4);
    shouldBe(Object.hasOwn(o4, symAdded), false);
}

for (let i = 0; i < 100; ++i) {
    let called1 = false;
    const o1 = makePolyProtoObject();
    Object.setPrototypeOf(o1, { set addedByVal(value) { called1 = value; } });
    addPropertyByVal(o1, "addedByVal", i + 1);
    shouldBe(called1, i + 1);
    shouldBe(Object.hasOwn(o1, "addedByVal"), false);

    let called2 = false;
    const o2 = makePolyProtoObject();
    Object.setPrototypeOf(o2, { set [symAdded](value) { called2 = value; } });
    addPropertyByValSym(o2, symAdded, i + 2);
    shouldBe(called2, i + 2);
    shouldBe(Object.hasOwn(o2, symAdded), false);

    let called3 = false;
    const o3 = makeGrowingObject(2, true);
    Object.setPrototypeOf(o3, { set addedByVal(value) { called3 = value; } });
    addPropertyByValOutOfLine(o3, "addedByVal", i + 3);
    shouldBe(called3, i + 3);
    shouldBe(Object.hasOwn(o3, "addedByVal"), false);

    let called4 = false;
    const o4 = makeGrowingObject(2, true);
    Object.setPrototypeOf(o4, { set [symAdded](value) { called4 = value; } });
    addPropertyByValSymOutOfLine(o4, symAdded, i + 4);
    shouldBe(called4, i + 4);
    shouldBe(Object.hasOwn(o4, symAdded), false);
}
