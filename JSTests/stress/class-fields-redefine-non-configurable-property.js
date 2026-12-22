function shouldBe(actual, expected, create) {
    if (actual !== expected)
        throw new Error(`Expected ${expected} but got ${actual}: ${create}`);
}

class Base {
    constructor(object) { return object; }
}

const key = "x";
class NamedField extends Base { x = 1; }
class ComputedField extends Base { [key] = 1; }
class PrivateBrand extends Base { #method() { } }

function defineNonConfigurable(object, name) {
    return Object.defineProperty(object, name, { value: 0, writable: true, enumerable: true, configurable: false });
}

function deleteProperty(object, name) {
    delete object[name];
    return object;
}

const definable = [
    () => ({}),
    () => ({ x: 0 }),
    () => ({ get x() { return 0; } }),
    () => Object.defineProperty({}, "x", { value: 0, configurable: true }),
    () => $vm.toCacheableDictionary({ x: 0 }),
    () => defineNonConfigurable({}, "y"),
    () => defineNonConfigurable({ x: 0 }, "y"),
];

const notDefinable = [
    // Ways for a property to become non-configurable.
    () => defineNonConfigurable({}, "x"),
    () => defineNonConfigurable({ x: 0 }, "x"),
    () => defineNonConfigurable($vm.toCacheableDictionary({}), "x"),
    () => defineNonConfigurable($vm.toUncacheableDictionary({ x: 0 }), "x"),
    () => Object.defineProperty({}, "x", { get() { return 0; } }),

    // Transitions taken after it became non-configurable.
    () => Object.assign(defineNonConfigurable({}, "x"), { y: 0 }),
    () => Object.assign(defineNonConfigurable({}, "x"), [0]),
    () => deleteProperty(defineNonConfigurable({ y: 0 }, "x"), "y"),
    () => Object.setPrototypeOf(defineNonConfigurable({}, "x"), null),
    () => $vm.toCacheableDictionary(defineNonConfigurable({}, "x")),
    () => new PrivateBrand(defineNonConfigurable({}, "x")),
];

function test(Class, create, shouldDefine) {
    const object = create();
    let didDefine = true;
    try {
        new Class(object);
    } catch (error) {
        shouldBe(error instanceof TypeError, true, create);
        didDefine = false;
    }
    shouldBe(didDefine, shouldDefine, create);
    shouldBe(object.x, shouldDefine ? 1 : 0, create);
    shouldBe(Object.getOwnPropertyDescriptor(object, "x").configurable, shouldDefine, create);
}

function testAll(Class) {
    for (const create of definable)
        test(Class, create, true);
    for (const create of notDefinable)
        test(Class, create, false);
}

for (const Class of [NamedField, ComputedField]) {
    testAll(Class);
    for (let i = 0; i < testLoopCount; ++i)
        new Class({});
    testAll(Class);
}
