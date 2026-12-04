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
        throw new Error(`expected a TypeError but got ${error}`);
}

class DerivedString extends String { }
const symbol = Symbol("0");

function addNamed(object, value) { object.foo = value; }
noInline(addNamed);
function addSymbol(object, value) { object[symbol] = value; }
noInline(addSymbol);
function putByVal(object, key, value) { object[key] = value; }
noInline(putByVal);
function putLengthSloppy(object) { object.length = 42; }
noInline(putLengthSloppy);
function putLengthStrict(object) { "use strict"; object.length = 42; }
noInline(putLengthStrict);
function putIndexSloppy(object) { object[0] = "x"; }
noInline(putIndexSloppy);

for (let i = 0; i < testLoopCount / 2; ++i) {
    const inheriting = Object.create(new String("abc"));
    for (const object of [new String("abc"), new DerivedString("abc"), inheriting]) {
        addNamed(object, i);
        shouldBe(object.foo, i);
        shouldBe(Object.hasOwn(object, "foo"), true);
        addSymbol(object, i);
        shouldBe(object[symbol], i);
        putByVal(object, "bar", i);
        shouldBe(object.bar, i);

        // "length" and the indices within the string are not in the structure and stay read-only.
        putLengthSloppy(object);
        putByVal(object, "length", 42);
        shouldBe(object.length, 3);
        if (object !== inheriting) {
            putIndexSloppy(object);
            shouldBe(object[0], "a");
        }
    }
    if (!(i % 100)) {
        shouldThrowTypeError(() => putLengthStrict(new String("abc")));
        shouldThrowTypeError(() => putLengthStrict(Object.create(new String("abc"))));
    }
}

// Reflect.set with a String object as the receiver.
function reflectSet(target, key, value, receiver) { return Reflect.set(target, key, value, receiver); }
noInline(reflectSet);
for (let i = 0; i < 200; ++i) {
    const receiver = new String("abc");
    shouldBe(reflectSet({}, "foo", i, receiver), true);
    shouldBe(receiver.foo, i);
    shouldBe(reflectSet({}, "length", i, receiver), false);
    shouldBe(receiver.length, 3);

    const withAccessor = new String("abc");
    Object.defineProperty(withAccessor, "foo", { get() { return 1; }, set() { throw new Error("should not be called"); }, configurable: true });
    shouldBe(reflectSet({}, "foo", i, withAccessor), false);
    shouldBe(withAccessor.foo, 1);

    const withReadOnly = new String("abc");
    Object.defineProperty(withReadOnly, "foo", { value: 1, writable: false });
    shouldBe(reflectSet({}, "foo", i, withReadOnly), false);

    shouldBe(reflectSet({}, "foo", i, Object.preventExtensions(new String("abc"))), false);
    shouldBe(reflectSet(new Proxy({}, {}), "foo", i, new String("abc")), true);
}

// A setter or a read-only property that appears on the prototype chain has to be observed by the compiled code.
let setterCalls = 0;
Object.defineProperty(String.prototype, "foo", { set(value) { ++setterCalls; }, configurable: true });
for (let i = 0; i < 100; ++i) {
    const object = new String("abc");
    addNamed(object, i);
    shouldBe(Object.hasOwn(object, "foo"), false);
}
shouldBe(setterCalls, 100);
Object.defineProperty(String.prototype, "foo", { value: "readonly", writable: false, configurable: true });
for (let i = 0; i < 100; ++i) {
    const object = new String("abc");
    addNamed(object, i);
    shouldBe(object.foo, "readonly");
}
delete String.prototype.foo;
