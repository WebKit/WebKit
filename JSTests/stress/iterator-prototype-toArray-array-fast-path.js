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

function test(array, expected, prepare = () => { }) {
    const iterator = Array.prototype.values.call(array);
    prepare(array, iterator);
    const result = iterator.toArray();
    shouldBeArray(result, expected);
    shouldBe(Object.getPrototypeOf(result), Array.prototype);

    result[0] = "changed";
    shouldBe(result[0], "changed");
    shouldBe(array[0] !== "changed", true);

    Reflect.set(array, array.length, "late");
    shouldBeArray(iterator.toArray(), []);
    shouldBe(iterator.next().done, true);
}

function testElements() {
    const object = { };
    test([], []);
    test([3, 2, 1], [3, 2, 1]);
    test([1, 2.5, -0, Infinity], [1, 2.5, -0, Infinity]);
    test([1.5, NaN], [1.5, NaN]);
    test([1, 2.5, "three", object, null, undefined], [1, 2.5, "three", object, null, undefined]);
    test([1, 2], [1, 2], array => ensureArrayStorage(array));
    test([1, 2], [1, 2], Object.seal);
    test([1, 2], [1, 2], Object.freeze);

    test(new Array(2), [undefined, undefined]);
    test([1, , 3, ,], [1, undefined, 3, undefined]);
    test([, 2.5], [undefined, 2.5]);
    test([object, , "three"], [object, undefined, "three"]);
    test([1, , 3, ,], [1, undefined, 3, undefined], array => ensureArrayStorage(array));
    test(Object.setPrototypeOf([1, , 3], [4, 5, 6]), [1, 5, 3]);

    test(new (class extends Array { })(1, 2), [1, 2]);
    test({ length: 2, 0: 1, 1: 2, 2: 3 }, [1, 2]);
    test(new Uint8Array([1, 2]), [1, 2]);
}

function testIteratorStates() {
    test([1], [], (array, iterator) => iterator.next());
    test([1, 2, 3], [2, 3], (array, iterator) => iterator.next());
    test([1], [1, 2.5], array => array.push(2.5));
    test([1, 2, 3], [1], array => array.length = 1);

    test([], [], (array, iterator) => {
        iterator.next();
        array.push(1);
    });
}

function testGetters() {
    function withGetter(get) {
        return (array, iterator) => Object.defineProperty(array, 1, { get: () => get(array, iterator) });
    }

    test([1, 2, 3], [1, 4, 3, "pushed"], withGetter(array => array.push("pushed")));
    test([1, 2, 3], [1, 3], withGetter(array => array.pop()));
    test([1, 2, 3, 4], [1, 3, 4], withGetter((array, iterator) => iterator.next().value));
}

testElements();
testIteratorStates();
testGetters();

shouldBeArray(["a", "b"].keys().toArray(), [0, 1]);
shouldBeArray(["a", "b"].entries().toArray(), [[0, "a"], [1, "b"]]);

const realms = [globalThis, createGlobalObject()];
for (const toArrayRealm of realms) {
    for (const iteratorRealm of realms) {
        for (const arrayRealm of realms) {
            const iterator = iteratorRealm.Array.prototype.values.call(arrayRealm.Array.of(1, 2));
            const result = toArrayRealm.Iterator.prototype.toArray.call(iterator);
            shouldBeArray(result, [1, 2]);
            shouldBe(Object.getPrototypeOf(result), toArrayRealm.Array.prototype);
        }
    }
}

for (const getHolder of [iterator => iterator, Object.getPrototypeOf]) {
    const iterator = createGlobalObject().Array.prototype.values.call([1, 2]);
    const next = iterator.next;
    getHolder(iterator).next = function () {
        const { value, done } = next.call(this);
        return { value: value * 10, done };
    };
    shouldBeArray(iterator.toArray(), [10, 20]);
}

{
    const realm = createGlobalObject();
    const array = realm.eval("[1, , 3]");
    realm.Array.prototype[1] = 2;
    test(array, [1, 2, 3]);
}

Object.defineProperty(Array.prototype, 100, { set() { } });
test(realms[1].Array.of(1, 2), [1, 2]);
testElements();
testIteratorStates();
