function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

globalThis.ownProp = 10;
globalThis.replaceProp = { n: 0 };
Object.prototype.protoPropForGlobalProxy = 42;

let getterThis = null;
let setterThis = null;
let setterVal = null;
Object.defineProperty(globalThis, "accessorProp", {
    get() {
        getterThis = this;
        return 77;
    },
    set(v) {
        setterThis = this;
        setterVal = v;
    },
    configurable: true,
});

function loadOwn(o) { return o.ownProp; }
function loadProto(o) { return o.protoPropForGlobalProxy; }
function loadMiss(o) { return o.definitelyMissingGlobalProxyProp; }
function loadGetter(o) { return o.accessorProp; }
function replaceStrict(o, v) { "use strict"; o.replaceProp = v; }
function setStrict(o, v) { "use strict"; o.accessorProp = v; }
function setSloppy(o, v) { o.accessorProp = v; }

noInline(loadOwn);
noInline(loadProto);
noInline(loadMiss);
noInline(loadGetter);
noInline(replaceStrict);
noInline(setStrict);
noInline(setSloppy);

const plain = {
    ownProp: 99,
    replaceProp: { n: -1 },
    get accessorProp() { getterThis = this; return 88; },
    set accessorProp(v) { setterThis = this; setterVal = v; },
};

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(loadOwn(globalThis), 10);
    shouldBe(loadOwn(plain), 99);

    shouldBe(loadProto(globalThis), 42);
    shouldBe(loadProto(plain), 42);

    shouldBe(loadMiss(globalThis), undefined);
    shouldBe(loadMiss(plain), undefined);

    shouldBe(loadGetter(globalThis), 77);
    shouldBe(getterThis, globalThis);
    shouldBe(loadGetter(plain), 88);
    shouldBe(getterThis, plain);

    const obj = { n: i };
    replaceStrict(globalThis, obj);
    shouldBe(globalThis.replaceProp, obj);
    shouldBe(globalThis.replaceProp.n, i);
    replaceStrict(plain, obj);
    shouldBe(plain.replaceProp, obj);

    setStrict(globalThis, i);
    shouldBe(setterThis, globalThis);
    shouldBe(setterVal, i);
    setSloppy(globalThis, i + 1);
    shouldBe(setterThis, globalThis);
    shouldBe(setterVal, i + 1);
    setStrict(plain, -i);
    shouldBe(setterThis, plain);
    shouldBe(setterVal, -i);
}

function storeFreshOnGlobal(sentinel) {
    replaceStrict(globalThis, { n: sentinel });
}
noInline(storeFreshOnGlobal);

fullGC();
storeFreshOnGlobal(12345);
for (let i = 0; i < 1000; ++i)
    ({ a: i, b: i + 1 });
edenGC();
shouldBe(globalThis.replaceProp.n, 12345);
fullGC();
shouldBe(globalThis.replaceProp.n, 12345);
