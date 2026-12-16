function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected: ${String(expected)}`);
}

function getByVal(o, k) { return o[k]; }
function inByVal(o, k) { return k in o; }
noInline(getByVal);
noInline(inByVal);

class Base {
    constructor() {
        this.a = 1;
        this.b = 2;
    }
}
class Derived extends Base {
    getSuper(k) { return super[k]; }
}
noInline(Derived.prototype.getSuper);

const plain1 = { a: 1, b: 2 };
const plain2 = { a: 3, b: 4, c: 5 };
const withNeg = { a: 1, b: 2, ["-1"]: 99 };
const derived = new Derived;

for (let i = 0; i < testLoopCount; ++i) {
    const o = (i & 1) ? plain1 : plain2;
    shouldBe(getByVal(o, i & 7), undefined);
    shouldBe(inByVal(o, i & 7), false);
    shouldBe(getByVal(withNeg, 0), undefined);
    shouldBe(inByVal(withNeg, 0), false);
    shouldBe(derived.getSuper(i & 7), undefined);
}

for (let i = 0; i < 200; ++i) {
    shouldBe(getByVal(plain1, -1), undefined);
    shouldBe(inByVal(plain1, -1), false);
    shouldBe(getByVal(withNeg, -1), 99);
    shouldBe(inByVal(withNeg, -1), true);
}

shouldBe(getByVal(plain1, "a"), 1);
shouldBe(inByVal(plain1, "a"), true);
shouldBe(getByVal(plain1, 1.5), undefined);
shouldBe(inByVal(plain1, 1.5), false);

const mutating = { a: 1, b: 2 };
shouldBe(getByVal(mutating, 0), undefined);
shouldBe(inByVal(mutating, 0), false);
mutating[0] = 42;
shouldBe(getByVal(mutating, 0), 42);
shouldBe(inByVal(mutating, 0), true);

const proto = {};
const child = Object.create(proto);
child.x = 1;
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(getByVal(child, 2), undefined);
    shouldBe(inByVal(child, 2), false);
}
proto[2] = 77;
shouldBe(getByVal(child, 2), 77);
shouldBe(inByVal(child, 2), true);
