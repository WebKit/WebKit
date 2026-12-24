function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function klass(value) {
    return value.klass;
}
noInline(klass);

function tag(value) {
    return value.tag;
}
noInline(tag);

function shape(value) {
    return value.shape;
}
noInline(shape);

function kind(value) {
    return value.kind;
}
noInline(kind);

var matrix = { klass: "Matrix" };
for (var i = 0; i < testLoopCount; ++i) {
    shouldBe(klass(i), undefined);
    shouldBe(klass(i + 0.5), undefined);
    shouldBe(klass(matrix), "Matrix");
    shouldBe(klass(true), undefined);
    shouldBe(tag(i), undefined);
    shouldBe(shape(i * 0.25), undefined);
    shouldBe(kind(i), undefined);
}

var threw = false;
try {
    klass(undefined);
} catch (error) {
    threw = error instanceof TypeError;
}
shouldBe(threw, true);

Number.prototype.klass = "Number";
shouldBe(klass(42), "Number");
shouldBe(klass(4.5), "Number");
shouldBe(klass(matrix), "Matrix");

Object.prototype.tag = "Object";
shouldBe(tag(42), "Object");
shouldBe(tag(4.5), "Object");

Object.defineProperty(Number.prototype, "shape", {
    get() { "use strict"; return typeof this; },
    configurable: true
});
shouldBe(shape(42), "number");
shouldBe(shape(4.5), "number");

var numberPrototypeParent = Object.getPrototypeOf(Number.prototype);
Object.setPrototypeOf(Number.prototype, { kind: "swapped" });
shouldBe(kind(42), "swapped");
shouldBe(kind(4.5), "swapped");
Object.setPrototypeOf(Number.prototype, numberPrototypeParent);
