function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + String(actual) + ", expected: " + String(expected));
}

function shouldThrow(func, errorType, message) {
    let error = null;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof errorType))
        throw new Error("bad error: " + String(error));
    if (message !== undefined)
        shouldBe(error.message, message);
}

// Each case has its own CodeBlock, so that it starts in LLInt with empty inline caches. The source must be unique,
// because functions created by the Function constructor from the same source can share one.
let functionCount = 0;
function createInstanceOf() {
    return new Function("value", "constructor", `return value instanceof constructor; // ${functionCount++}`);
}

function Other() { }

// Deep chain.
{
    let instanceOf = createInstanceOf();
    function First() { }
    function Middle() { }
    function Last() { }
    let object = First.prototype;
    for (let i = 0; i < 50; ++i) {
        object = Object.create(object);
        if (i === 25)
            Middle.prototype = object;
    }
    Last.prototype = object;
    let leaf = Object.create(object);

    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(instanceOf(leaf, First), true);
        shouldBe(instanceOf(leaf, Middle), true);
        shouldBe(instanceOf(leaf, Last), true);
        shouldBe(instanceOf(leaf, Object), true);
        shouldBe(instanceOf(leaf, Other), false);
        // An object is not an instance of a constructor whose prototype is the object itself.
        shouldBe(instanceOf(Last.prototype, Last), false);
        shouldBe(instanceOf(Last.prototype, Middle), true);
    }
}

// Null prototype.
{
    let instanceOf = createInstanceOf();
    function NullRooted() { }
    NullRooted.prototype = Object.create(null);
    let direct = Object.create(null);
    let indirect = new NullRooted;

    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(instanceOf(direct, Object), false);
        shouldBe(instanceOf(direct, NullRooted), false);
        shouldBe(instanceOf(indirect, Object), false);
        shouldBe(instanceOf(indirect, NullRooted), true);
        shouldBe(instanceOf(Object.prototype, Object), false);
    }
}

// The destination is also the value.
{
    let instanceOf = new Function("value", "constructor", "value = value instanceof constructor; return value;");
    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(instanceOf([], Array), true);
        shouldBe(instanceOf([], Object), true);
        shouldBe(instanceOf([], Other), false);
    }
}

// Proxy as the value, and in the middle of the chain.
{
    let instanceOf = createInstanceOf();
    function Target() { }
    let count = 0;
    let result = Target.prototype;
    let proxy = new Proxy({}, {
        getPrototypeOf() {
            ++count;
            return result;
        }
    });
    let object = Object.create(Object.create(proxy));
    function ProxyConstructor() { }
    ProxyConstructor.prototype = proxy;

    for (let i = 0; i < testLoopCount; ++i) {
        count = 0;
        shouldBe(instanceOf(proxy, Target), true);
        shouldBe(count, 1);
        shouldBe(instanceOf(object, Target), true);
        shouldBe(count, 2);
        shouldBe(instanceOf(object, Object), true);
        shouldBe(count, 3);
        shouldBe(instanceOf(object, Other), false);
        shouldBe(count, 4);
        // The proxy is the prototype that we look for, so its trap is not called.
        shouldBe(instanceOf(object, ProxyConstructor), true);
        shouldBe(count, 4);

        result = null;
        shouldBe(instanceOf(object, Target), false);
        shouldBe(count, 5);
        result = Target.prototype;
    }
}

// Proxy whose trap throws.
{
    let instanceOf = createInstanceOf();
    let object = Object.create(new Proxy({}, {
        getPrototypeOf() {
            throw new RangeError("from trap");
        }
    }));
    for (let i = 0; i < testLoopCount; ++i)
        shouldThrow(() => instanceOf(object, Other), RangeError, "from trap");
}

// Global proxy, which overrides getPrototype.
{
    let instanceOf = createInstanceOf();
    let object = Object.create(globalThis);
    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(instanceOf(globalThis, Object), true);
        shouldBe(instanceOf(globalThis, Other), false);
        shouldBe(instanceOf(object, Object), true);
        shouldBe(instanceOf(object, Other), false);
    }
}

// Poly proto, as the value and in the middle of the chain.
{
    let instanceOf = createInstanceOf();
    function createClass() {
        function Class() {
            this.field = 42;
        }
        new Class;
        return Class;
    }
    let classes = [];
    for (let i = 0; i < 20; ++i)
        classes.push(createClass());
    let A = classes[18];
    let B = classes[19];
    let a = new A;
    let b = new B;
    let derivedFromA = Object.create(a);

    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(instanceOf(a, A), true);
        shouldBe(instanceOf(a, B), false);
        shouldBe(instanceOf(a, Object), true);
        shouldBe(instanceOf(b, A), false);
        shouldBe(instanceOf(b, B), true);
        shouldBe(instanceOf(derivedFromA, A), true);
        shouldBe(instanceOf(derivedFromA, B), false);
        shouldBe(instanceOf(derivedFromA, Object), true);
    }
}

// A prototype property that is not an object.
{
    let message = "instanceof called on an object with an invalid prototype property.";
    for (let prototype of [undefined, null, true, 42, 1.5, "string", Symbol("symbol"), 42n]) {
        let instanceOf = createInstanceOf();
        function Invalid() { }
        Invalid.prototype = prototype;
        for (let i = 0; i < testLoopCount / 50; ++i) {
            shouldThrow(() => instanceOf({}, Invalid), TypeError, message);
            shouldThrow(() => instanceOf(Object.create(null), Invalid), TypeError, message);
            // The prototype is not looked at when the value is not an object.
            shouldBe(instanceOf(42, Invalid), false);
            shouldBe(instanceOf("string", Invalid), false);
        }
    }
}

// The prototype comes from a getter, which goes through the slow path of the property load.
{
    let instanceOf = createInstanceOf();
    function Target() { }
    let arrow = () => { };
    Object.defineProperty(arrow, "prototype", { get() { return Target.prototype; } });
    let object = new Target;
    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(instanceOf(object, arrow), true);
        shouldBe(instanceOf({}, arrow), false);
    }
}

// The prototype chain changes between two runs of the same call site.
{
    let instanceOf = createInstanceOf();
    function Target() { }
    let middle = {};
    let object = Object.create(middle);
    for (let i = 0; i < testLoopCount / 10; ++i) {
        shouldBe(instanceOf(object, Target), false);
        Object.setPrototypeOf(middle, Target.prototype);
        shouldBe(instanceOf(object, Target), true);
        Object.setPrototypeOf(middle, null);
        shouldBe(instanceOf(object, Target), false);
        shouldBe(instanceOf(object, Object), false);
        Object.setPrototypeOf(middle, Object.prototype);
    }
}
