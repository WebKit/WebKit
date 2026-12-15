function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${String(expected)} but got ${String(actual)}`);
}

function shouldThrowTypeError(func) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof TypeError))
        throw new Error(`expected a TypeError but got ${String(error)}`);
}

const handler = new Proxy({}, {
    get(target, name) {
        if (name === "isExtensible")
            return undefined;
        throw new Error("unexpected trap: " + String(name));
    }
});

class Identity {
    constructor(object) { return object; }
}

// Each call makes a class with its own inline caches, since the source is different.
let stamperCount = 0;
function createStamper() {
    return new Function("Identity", `
        return class Stamper${stamperCount++} extends Identity {
            #value;
            constructor(object, value) { super(object); this.#value = value; }
            static get(object) { return object.#value; }
            static has(object) { return #value in object; }
        }`)(Identity);
}

function createDictionary() {
    const object = {};
    for (let i = 0; i < 200; ++i)
        object["d" + i] = i;
    for (let i = 0; i < 100; ++i)
        delete object["d" + i];
    return object;
}

function test(shapes) {
    const Stamper = createStamper();
    noInline(Stamper.get);
    noInline(Stamper.has);

    const stamped = [];
    function add(object) {
        new Stamper(object, stamped.length);
        stamped.push(object);
    }
    add(new Proxy({}, handler));
    add(new Proxy(function () { }, handler));
    for (let i = 0; i < shapes; ++i)
        add({ ["p" + i]: i });
    add(createDictionary());
    add($vm.createImpureGetter({}));
    const { proxy: revoked, revoke } = Proxy.revocable({}, {});
    add(revoked);
    revoke();

    const withoutField = [new Proxy(stamped[2], handler), new Proxy({}, handler), {}, Object.create(new Proxy({}, handler)), Object.create(stamped[2]), Object.create(null), createDictionary(), $vm.createImpureGetter(stamped[2])];

    for (let i = 0; i < testLoopCount / 4; ++i) {
        const index = i % stamped.length;
        shouldBe(Stamper.has(stamped[index]), true);
        shouldBe(Stamper.get(stamped[index]), index);
        if (!(i % 16)) {
            const object = withoutField[(i / 16) % withoutField.length];
            shouldBe(Stamper.has(object), false);
            shouldThrowTypeError(() => Stamper.get(object));
        }
    }

    for (const object of withoutField) {
        for (let i = 0; i < testLoopCount / 100; ++i)
            shouldBe(Stamper.has(object), false);
        new Stamper(object, 42);
        for (let i = 0; i < testLoopCount / 100; ++i) {
            shouldBe(Stamper.has(object), true);
            shouldBe(Stamper.get(object), 42);
        }
    }
    shouldBe(Stamper.has(new Proxy({}, handler)), false);
}

function testMonomorphic(create) {
    const Stamper = createStamper();
    noInline(Stamper.get);
    noInline(Stamper.has);
    const objects = [0, 1].map(i => {
        const object = create();
        new Stamper(object, i);
        return object;
    });
    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(Stamper.has(objects[i & 1]), true);
        shouldBe(Stamper.get(objects[i & 1]), i & 1);
    }
}

function testAbsence(object) {
    const Stamper = createStamper();
    noInline(Stamper.has);
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(Stamper.has(object), false);
    new Stamper(object, 42);
    for (let i = 0; i < testLoopCount / 10; ++i)
        shouldBe(Stamper.has(object), true);
}

testMonomorphic(() => new Proxy({}, handler));
testMonomorphic(() => $vm.createImpureGetter({}));
testAbsence({});
testAbsence(Object.create(null));
testAbsence(new Proxy({}, handler));
testAbsence($vm.createImpureGetter({}));
testAbsence(Object.create(new Proxy({}, handler)));
test(1);
test(4);
test(20);
