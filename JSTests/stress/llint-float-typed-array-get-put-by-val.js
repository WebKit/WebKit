//@ defaultRun
//@ runNoJIT

function shouldBe(actual, expected) {
    if (!Object.is(actual, expected))
        throw new Error("bad value: " + String(actual) + " expected " + String(expected));
}

function get(array, index) {
    return array[index];
}

function put(array, index, value) {
    array[index] = value;
}

const constructors = [Int8Array, Uint8Array, Uint8ClampedArray, Int16Array, Uint16Array, Int32Array, Uint32Array, Float16Array, Float32Array, Float64Array];
const object = { valueOf() { return 2.25; } };
const values = [0, 1, -1, 300, 1.5, -0, NaN, Infinity, -Infinity, 1e40, -1e-50, 1e-40, 0.1, 0x7fffffff, -0x80000000, "3.5", object, undefined, null, true];

for (let iteration = 0; iteration < testLoopCount / 200; ++iteration) {
    for (const value of values) {
        for (const constructor of constructors) {
            const array = new constructor(4);
            put(array, 2, value);
            shouldBe(get(array, 2), constructor.of(value)[0]);
            put(array, 4, value);
            shouldBe(get(array, 4), undefined);
            shouldBe(get(array, -1), undefined);
        }
    }
}

const bits = new Uint32Array([0x7fc00001, 0xff800000, 0x00000001, 0x3fc00000, 0xbe800000]);
const view = new Float32Array(bits.buffer);
for (let iteration = 0; iteration < testLoopCount / 100; ++iteration) {
    shouldBe(get(view, 0), NaN);
    shouldBe(get(view, 1), -Infinity);
    shouldBe(get(view, 2), Math.fround(1.401298464324817e-45));
    shouldBe(get(view, 3), 1.5);
    shouldBe(get(view, 4), -0.25);
}
