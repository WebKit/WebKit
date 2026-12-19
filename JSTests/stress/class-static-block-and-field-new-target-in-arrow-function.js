function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${String(expected)} but got ${String(actual)}`);
}

let log;

// Static blocks in arrow functions.
{
    function outer() { return () => class { static { log = new.target; } }; }

    log = "unset";
    outer()();
    shouldBe(log, undefined);

    log = "unset";
    new outer()();
    shouldBe(log, undefined);
}

// The arrow function must not throw even if the class is never evaluated.
{
    function outer() {
        return flag => {
            if (flag)
                (class { static { log = new.target; } });
            return 42;
        };
    }
    shouldBe(outer()(false), 42);

    log = "unset";
    shouldBe(outer()(true), 42);
    shouldBe(log, undefined);
}

// Arrow functions with non-simple parameter lists.
{
    function outer() {
        return (C = class { static { log = new.target; } }, value = 1) => value;
    }
    log = "unset";
    shouldBe(outer()(), 1);
    shouldBe(log, undefined);
}

// Async arrow functions.
{
    function outer() {
        return async () => {
            class C { static { log = new.target; } }
            return 42;
        };
    }
    let result;
    log = "unset";
    outer()().then(value => { result = value; }, error => { result = error; });
    drainMicrotasks();
    shouldBe(result, 42);
    shouldBe(log, undefined);
}

// Nested classes and arrow functions.
{
    function outer() {
        return () => () => class {
            static {
                class D {
                    static { log = new.target; }
                    static [String(new.target)] = new.target;
                }
                shouldBe(Object.hasOwn(D, "undefined"), true);
            }
        };
    }
    log = "unset";
    outer()()();
    shouldBe(log, undefined);
}

// Class fields in arrow functions.
{
    function outer() { return () => class { static x = new.target; y = new.target; }; }
    let C = outer()();
    shouldBe(Object.hasOwn(C, "x"), true);
    shouldBe(C.x, undefined);
    let instance = new C;
    shouldBe(Object.hasOwn(instance, "y"), true);
    shouldBe(instance.y, undefined);
}

// Arrow functions in global code, and eval code.
{
    log = "unset";
    (() => class { static { log = new.target; } })();
    shouldBe(log, undefined);

    shouldBe((() => class { static x = new.target; })().x, undefined);

    shouldBe((0, eval)("(class { static x = new.target; })").x, undefined);
    shouldBe((0, eval)("new (class { x = new.target; })").x, undefined);
    shouldBe((0, eval)("let value = 'unset'; (class { static { value = new.target; } }); value"), undefined);
    shouldBe((0, eval)("(() => class { static x = new.target; })()").x, undefined);
    shouldBe(eval("(class { static x = new.target; })").x, undefined);

    function inDirectEval() { return eval("(() => class { static x = new.target; static { log = new.target; } })()"); }
    log = "unset";
    shouldBe(inDirectEval().x, undefined);
    shouldBe(log, undefined);
}

// new.target of the enclosing function must be kept.
{
    function before() {
        return (() => {
            let result = new.target;
            (class { static x = new.target; static { log = new.target; } });
            return [result];
        })();
    }
    shouldBe((new before())[0], before);

    function after() {
        return (() => {
            (class { static x = new.target; static { log = new.target; } });
            return [new.target];
        })();
    }
    shouldBe((new after())[0], after);

    function computedKey() {
        return (() => {
            class C {
                static a = new.target;
                static { log = new.target; }
                static [(log = "key", new.target.name)] = new.target;
            }
            return C;
        })();
    }
    let C = new computedKey();
    shouldBe(Object.hasOwn(C, "computedKey"), true);
    shouldBe(C.computedKey, undefined);
    shouldBe(C.a, undefined);

    function heritage() {
        return (() => class extends new.target { static x = new.target; static { log = new.target; } })();
    }
    shouldBe(Object.getPrototypeOf(new heritage()), heritage);

    function notArrow() {
        class C { static x = new.target; static { log = new.target; } }
        return [new.target];
    }
    shouldBe((new notArrow())[0], notArrow);

    class Base { }
    class Derived extends Base {
        constructor() {
            let construct = () => {
                (class { static x = new.target; static { log = new.target; } });
                super();
            };
            construct();
        }
    }
    shouldBe(Object.getPrototypeOf(new Derived), Derived.prototype);
}
