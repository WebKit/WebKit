function shouldBe(actual, expected) {
    if (!Object.is(actual, expected))
        throw new Error(`expected ${String(expected)} but got ${String(actual)}`);
}

function shouldBeArray(actual, expected) {
    shouldBe(Array.isArray(actual), true);
    shouldBe(actual.length, expected.length);
    for (let i = 0; i < expected.length; ++i) {
        shouldBe(Object.hasOwn(actual, i), true);
        if (Array.isArray(expected[i]))
            shouldBeArray(actual[i], expected[i]);
        else
            shouldBe(actual[i], expected[i]);
    }
}

function range(start, end) {
    return Array.from({ length: end - start }, (_, i) => start + i);
}

const variants = [
    { type: "Map", kind: "keys", add: (map, key, element) => map.set(element, "unused") },
    { type: "Map", kind: "values", add: (map, key, element) => map.set(key, element) },
    { type: "Set", kind: "values", add: (set, key, element) => set.add(element) },
];

function create({ type, kind, add }, elements, realm = globalThis) {
    const collection = new realm[type];
    for (let i = 0; i < elements.length; ++i)
        add(collection, i, elements[i]);
    return { collection, iterator: collection[kind]() };
}

function testIteratorStates(variant) {
    function test(elements, prepare, expected) {
        const { collection, iterator } = create(variant, elements);
        prepare(collection, iterator);
        shouldBeArray(iterator.toArray(), expected);
        variant.add(collection, "late", "late");
        shouldBeArray(iterator.toArray(), []);
        shouldBe(iterator.next().done, true);
    }

    function addRange(collection, start, end) {
        for (let i = start; i < end; ++i)
            variant.add(collection, i, i);
    }

    for (const elements of [[], [3, 2, 1], [1, 2.5, Infinity], [1.5, NaN], [1, 2.5, "three", 4n, Symbol(), { }, null, undefined], range(100, 140)])
        test(elements, () => { }, elements);

    test([], collection => addRange(collection, 0, 2), [0, 1]);
    test([0], (collection, iterator) => iterator.next(), []);
    test([0, 1, 2], (collection, iterator) => iterator.next(), [1, 2]);
    test([0, 1, 2], collection => collection.delete(1), [0, 2]);
    test([0, 1, 2], collection => collection.clear(), []);

    test([0, 1, 2], (collection, iterator) => {
        iterator.next();
        collection.clear();
        addRange(collection, 3, 5);
    }, [3, 4]);

    test([0, 1, 2], (collection, iterator) => {
        iterator.next();
        iterator.next();
        collection.delete(0);
        addRange(collection, 3, 40);
    }, range(2, 40));

    test(range(0, 40), (collection, iterator) => {
        iterator.next();
        for (let i = 0; i < 38; ++i)
            collection.delete(i);
    }, [38, 39]);
}

for (const variant of variants)
    testIteratorStates(variant);

shouldBeArray(new Map([["a", 1], ["b", -0]]).values().toArray(), [1, -0]);
shouldBeArray(new Map([["a", 1], ["b", 2]]).entries().toArray(), [["a", 1], ["b", 2]]);
shouldBeArray(new Set([1, 2]).entries().toArray(), [[1, 1], [2, 2]]);

const otherRealm = createGlobalObject();
for (const variant of variants) {
    for (const [toArrayRealm, iteratorRealm] of [[globalThis, otherRealm], [otherRealm, globalThis]]) {
        const result = toArrayRealm.Iterator.prototype.toArray.call(create(variant, [1, 2], iteratorRealm).iterator);
        shouldBeArray(result, [1, 2]);
        shouldBe(Object.getPrototypeOf(result), toArrayRealm.Array.prototype);
    }
}

for (const variant of variants) {
    for (const getHolder of [iterator => iterator, Object.getPrototypeOf]) {
        const { iterator } = create(variant, [1, 2], createGlobalObject());
        const next = iterator.next;
        getHolder(iterator).next = function () {
            const { value, done } = next.call(this);
            return { value: value * 10, done };
        };
        shouldBeArray(iterator.toArray(), [10, 20]);
    }
}

Object.defineProperty(Array.prototype, 0, { set() { throw new Error("should not be called"); } });
for (const variant of variants)
    testIteratorStates(variant);
