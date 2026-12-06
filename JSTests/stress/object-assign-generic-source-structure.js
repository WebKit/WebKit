function shouldBe(actual, expected)
{
    if (actual !== expected)
        throw new Error("bad value: " + String(actual) + ", expected " + String(expected));
}

function shouldThrow(func, message)
{
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    shouldBe(String(error), message);
}

function dump(object)
{
    return Reflect.ownKeys(object).map(key => String(key) + "=" + String(object[key])).join();
}

function makeTarget(onHook)
{
    return Object.create({
        get unrelated() { return 1; },
        get hook() { return 1; },
        set hook(value) { onHook(value, this); },
    });
}

const symbol = Symbol("symbol");
const assign = Object.assign;
function assignInJIT(target, source) { return Object.assign(target, source); }
noInline(assignInJIT);

function test(assign)
{
    shouldBe(dump(assign(makeTarget(), { a: 1, b: 2 })), "a=1,b=2");
    shouldBe(dump(assign(makeTarget(), { })), "");
    {
        let log = [];
        let proto = { };
        for (let key of ["x", "y", symbol])
            Object.defineProperty(proto, key, { set(value) { log.push(String(key) + value); } });
        assign(Object.create(proto), { [symbol]: 1, x: 2, y: 3 });
        shouldBe(log.join(), "x2,y3,Symbol(symbol)1");
    }
    {
        let source = { a: 1 };
        Object.defineProperty(source, "hidden", { value: 2, enumerable: false });
        source.b = 3;
        shouldBe(dump(assign(makeTarget(), source)), "a=1,b=3");
        shouldBe(dump(assign(makeTarget(), { a: 1, 3: "three", 0: "zero" })), "0=zero,3=three,a=1");
    }
    {
        let source = { hook: 0, a: 1, b: 2 };
        shouldBe(dump(assign(makeTarget(() => { delete source.a; }), source)), "b=2");

        source = { hook: 0, a: 1, b: 2 };
        shouldBe(dump(assign(makeTarget(() => { source.a = "new"; }), source)), "a=new,b=2");

        source = { hook: 0, a: 1, b: 2 };
        shouldBe(dump(assign(makeTarget(() => { source.c = 3; source[0] = 4; }), source)), "a=1,b=2");

        source = { hook: 0, a: 1, b: 2 };
        shouldBe(dump(assign(makeTarget(() => { Object.defineProperty(source, "a", { get() { return "getter"; } }); }), source)), "a=getter,b=2");

        source = { hook: 0, a: 1, b: 2 };
        shouldBe(dump(assign(makeTarget(() => { Object.defineProperty(source, "a", { enumerable: false }); }), source)), "b=2");

        source = { hook: 0 };
        Object.defineProperty(source, "a", { value: 1, enumerable: false, configurable: true });
        source.b = 2;
        shouldBe(dump(assign(makeTarget(() => { Object.defineProperty(source, "a", { enumerable: true }); }), source)), "a=1,b=2");
    }
    {
        let source = { a: 1, get b() { delete this.c; return 2; }, c: 3, d: 4 };
        shouldBe(dump(assign({ }, source)), "a=1,b=2,d=4");
        shouldBe(dump(assign({ }, source)), "a=1,b=2,d=4");
        shouldBe(dump(assign({ }, { a: 1, set b(value) { }, c: 3 })), "a=1,b=undefined,c=3");
        shouldBe(dump(assign({ }, { get a() { return this.b; }, b: 2 })), "a=2,b=2");
    }
    {
        let object = makeTarget((value, object) => { object.b = "new"; });
        Object.defineProperty(object, "a", { value: 1, writable: true, enumerable: true, configurable: true });
        Object.defineProperty(object, "b", { value: 2, writable: true, enumerable: true, configurable: true });
        shouldBe(dump(assign(object, object)), "a=1,b=2");
    }
    {
        let target = makeTarget(() => { throw new Error("setter"); });
        shouldThrow(() => assign(target, { a: 1, hook: 2, b: 3 }), "Error: setter");
        shouldBe(dump(target), "a=1");

        target = { };
        shouldThrow(() => assign(target, { a: 1, get hook() { throw new Error("getter"); }, b: 3 }), "Error: getter");
        shouldBe(dump(target), "a=1");

        target = Object.create(Object.freeze({ b: 1 }));
        shouldThrow(() => assign(target, { a: 1, b: 2, c: 3 }), "TypeError: Attempted to assign to readonly property.");
        shouldBe(dump(target), "a=1");
    }
    shouldBe(dump(assign([1], { a: 2 })), "0=1,length=1,a=2");
    shouldBe(assign(function () { }, { a: 2 }).a, 2);
    {
        let log = [];
        assign(new Proxy({ }, { set(target, key, value) { log.push(String(key) + value); return true; } }), { [symbol]: 1, a: 2 });
        shouldBe(log.join(), "a2,Symbol(symbol)1");
    }
    {
        class C {
            #field = 1;
            a = 2;
            static has(object) { return #field in object; }
        }
        let result = assign(makeTarget(), new C);
        shouldBe(dump(result), "a=2");
        shouldBe(C.has(result), false);

        result = assign(makeTarget(), JSON.parse('{"a":1,"__proto__":null}'));
        shouldBe(Object.getPrototypeOf(result), null);
        shouldBe(Object.keys(result).join(), "a");
    }
}

function testDictionary(assign)
{
    function makeDictionary(object)
    {
        for (let i = 0; i < 200; ++i)
            object["p" + i] = i;
        for (let i = 0; i < 200; ++i)
            delete object["p" + i];
    }
    {
        let source = { hook: 0, a: 1, b: 2 };
        shouldBe(dump(assign(makeTarget(() => {
            makeDictionary(source);
            delete source.a;
            gc();
        }), source)), "b=2");
    }
    {
        let source = { hook: 0, a: 1 };
        makeDictionary(source);
        source.b = 2;
        source.c = 3;
        shouldBe(dump(assign(makeTarget(() => { delete source.b; source.a = "new"; }), source)), "a=new,c=3");
    }
}

for (let i = 0; i < testLoopCount / 100; ++i) {
    test(assign);
    test(assignInJIT);
}
testDictionary(assign);
testDictionary(assignInJIT);
