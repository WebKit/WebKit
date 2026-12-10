function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(`${message}: expected ${String(expected)} but got ${String(actual)}`);
}

function structureID(object) {
    return describe(object).match(/StructureID: (\d+)/)[1];
}

const descriptors = {
    nonEnumerable: { value: 1, writable: true, enumerable: false, configurable: true },
    readOnly: { value: 1, writable: false, enumerable: true, configurable: true },
    getter: { get() { return 1; }, enumerable: true, configurable: true },
    accessor: { get() { return 1; }, set(value) { }, enumerable: false, configurable: true },
    plain: { value: 1, writable: true, enumerable: true, configurable: true },
};

// Deleting the same property from objects of the same shape should give them the same Structure.
for (const name in descriptors) {
    const make = () => {
        const object = Object.defineProperty({ ["first_" + name]: 1 }, "b", descriptors[name]);
        delete object.b;
        return object;
    };
    const first = make();
    shouldBe(structureID(make()), structureID(first), name);
}

// The inline caches should delete such properties correctly.
function remove(object) {
    "use strict";
    return delete object.b;
}
noInline(remove);

for (const name in descriptors) {
    for (let i = 0; i < testLoopCount; ++i) {
        const object = Object.defineProperty({ a: i }, "b", descriptors[name]);
        object.c = i + 1;
        shouldBe(remove(object), true, name);
        shouldBe("b" in object, false, name);
        shouldBe(object.b, undefined, name);
        shouldBe(object.a, i, name);
        shouldBe(object.c, i + 1, name);
        object.b = i + 2;
        const descriptor = Object.getOwnPropertyDescriptor(object, "b");
        shouldBe(descriptor.value, i + 2, name);
        shouldBe(descriptor.writable && descriptor.enumerable && descriptor.configurable, true, name);
    }
}

// A property that is not configurable should stay.
function removeSloppy(object) {
    return delete object.b;
}
noInline(removeSloppy);

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(removeSloppy(Object.defineProperty({}, "b", { value: 1, configurable: true })), true, "configurable");
    const object = Object.defineProperty({}, "b", { value: 1 });
    shouldBe(removeSloppy(object), false, "non-configurable");
    shouldBe(object.b, 1, "non-configurable");
}

// The length of a strict arguments object is not enumerable.
function removeLength(object) {
    "use strict";
    return delete object.length;
}
noInline(removeLength);

function getArguments() {
    "use strict";
    return arguments;
}
noInline(getArguments);

for (let i = 0; i < testLoopCount; ++i) {
    const args = getArguments(1, 2);
    shouldBe(removeLength(args), true, "arguments length");
    shouldBe(args.length, undefined, "arguments length");
    shouldBe(args[1], 2, "arguments element");
}
