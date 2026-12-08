function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

class Base {}

function makeAsyncIter() {
    let closed = 0;
    return {
        get closed() { return closed; },
        [Symbol.asyncIterator]() {
            return {
                next() { return { done: false, value: 1 }; },
                return() { closed++; return { done: true }; },
            };
        },
    };
}

function makeAsyncDisposable() {
    let disposed = 0;
    return {
        get disposed() { return disposed; },
        [Symbol.asyncDispose]() { disposed++; return Promise.resolve(); },
    };
}

function makeSyncDisposable() {
    let disposed = 0;
    return {
        get disposed() { return disposed; },
        [Symbol.dispose]() { disposed++; },
    };
}

let errors = [];
function track(promise) {
    promise.catch(e => errors.push(e));
}

// 1. for-await labeled break from nested captured lexical scope.
{
    let it = makeAsyncIter();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "for-await-break";
            instance = this;
            fn = async () => {
                this.x = 1;
                outer: {
                    for await (var v of it) {
                        let q = 1;
                        (() => q);
                        break outer;
                    }
                }
                let sum = 0;
                for (let i = 0; i < 10000; i++)
                    sum += i;
                return [this, sum];
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(it.closed, 1);
    shouldBe(result[0], instance);
    shouldBe(result[0].tag, "for-await-break");
}

// 2. for-await throw from nested captured lexical scope.
{
    let it = makeAsyncIter();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "for-await-throw";
            instance = this;
            fn = async () => {
                this.x = 1;
                try {
                    for await (var v of it) {
                        let q = 1;
                        (() => q);
                        throw new Error("boom");
                    }
                } catch (e) {
                    shouldBe(e.message, "boom");
                }
                let sum = 0;
                for (let i = 0; i < 10000; i++)
                    sum += i;
                return this;
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(it.closed, 1);
    shouldBe(result, instance);
}

// 3. for-await return from nested captured lexical scope.
{
    let it = makeAsyncIter();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "for-await-return";
            instance = this;
            fn = async () => {
                this.x = 1;
                for await (var v of it) {
                    let q = 1;
                    (() => q);
                    return this;
                }
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(it.closed, 1);
    shouldBe(result, instance);
}

// 4. for-await with captured loop `let` AND inner captured block scope + outer continue.
{
    let it = makeAsyncIter();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "for-await-let-continue";
            instance = this;
            fn = async () => {
                this.x = 1;
                let ran = 0;
                outer: for (let k = 0; k < 2; k++) {
                    for await (let v of it) {
                        let keepV = () => v;
                        {
                            let q = k;
                            (() => q);
                            ran++;
                            continue outer;
                        }
                    }
                }
                let sum = 0;
                for (let i = 0; i < 10000; i++)
                    sum += i;
                return [this, ran];
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(it.closed, 2);
    shouldBe(result[0], instance);
    shouldBe(result[1], 2);
}

// 5. await using: break, throw, return, and null-disposable trailing await.
{
    let d1 = makeAsyncDisposable();
    let d2 = makeAsyncDisposable();
    let d3 = makeSyncDisposable();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "await-using";
            instance = this;
            fn = async () => {
                this.x = 1;
                outer: {
                    await using u1 = d1;
                    {
                        let q = 1;
                        (() => q);
                        break outer;
                    }
                }
                try {
                    await using u2 = d2;
                    {
                        let q = 2;
                        (() => q);
                        throw new Error("dispose-throw");
                    }
                } catch (e) {
                    shouldBe(e.message, "dispose-throw");
                }
                outer2: {
                    using s = d3;
                    await using n = null;
                    {
                        let q = 3;
                        (() => q);
                        break outer2;
                    }
                }
                let sum = 0;
                for (let i = 0; i < 10000; i++)
                    sum += i;
                return this;
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(d1.disposed, 1);
    shouldBe(d2.disposed, 1);
    shouldBe(d3.disposed, 1);
    shouldBe(result, instance);
}

// 6. for (await using x of ...) + nested sync using inside for-await.
{
    let it = makeAsyncIter();
    let d1 = makeAsyncDisposable();
    let d2 = makeSyncDisposable();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "nested-using-for-await";
            instance = this;
            fn = async () => {
                this.x = 1;
                outer: for (await using u of [d1]) {
                    let q = 1;
                    (() => q);
                    break outer;
                }
                outer2: for await (var v of it) {
                    using s = d2;
                    {
                        let q = 2;
                        (() => q);
                        break outer2;
                    }
                }
                let sum = 0;
                for (let i = 0; i < 10000; i++)
                    sum += i;
                return this;
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(d1.disposed, 1);
    shouldBe(d2.disposed, 1);
    shouldBe(it.closed, 1);
    shouldBe(result, instance);
}

// 7. switch with await using + nested captured lexical scope.
{
    let d1 = makeAsyncDisposable();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "switch-await-using";
            instance = this;
            fn = async () => {
                this.x = 1;
                switch (0) {
                case 0: {
                    await using u = d1;
                    {
                        let q = 1;
                        (() => q);
                        break;
                    }
                }
                }
                return this;
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(d1.disposed, 1);
    shouldBe(result, instance);
}

// 8. User try/finally awaiting after break through synthesized finally, and throw from captured catch scope.
{
    let it = makeAsyncIter();
    let d1 = makeAsyncDisposable();
    let fn, instance;
    class Derived extends Base {
        constructor() {
            var a0 = 1, a1 = 2, a2 = 3, a3 = 4;
            let keep = () => [a0, a1, a2, a3];
            super();
            this.tag = "outer-finally-and-catch";
            instance = this;
            fn = async () => {
                this.x = 1;
                let finallyThis;
                outer: try {
                    for await (var v of it) {
                        let q = 1;
                        (() => q);
                        break outer;
                    }
                } finally {
                    await Promise.resolve();
                    finallyThis = this;
                }
                shouldBe(finallyThis, instance);

                try {
                    await using u = d1;
                    try {
                        throw new Error("inner");
                    } catch (e) {
                        let keepE = () => e;
                        throw new Error(keepE().message + "-rethrown");
                    }
                } catch (e) {
                    shouldBe(e.message, "inner-rethrown");
                }
                return this;
            };
        }
    }
    new Derived();
    let result;
    track(fn().then(r => { result = r; }));
    drainMicrotasks();
    shouldBe(it.closed, 1);
    shouldBe(d1.disposed, 1);
    shouldBe(result, instance);
}

// 9. Sloppy with-scope inside for-await and generator return() through for-of / using.
{
    let it = makeAsyncIter();
    let d1 = makeSyncDisposable();
    async function sloppyWithForAwait(obj) {
        outer: for await (var v of it) {
            with (obj) {
                let q = a;
                (() => q);
                break outer;
            }
        }
        return obj.a;
    }
    let res;
    track(sloppyWithForAwait({ a: 42 }).then(r => { res = r; }));
    drainMicrotasks();
    shouldBe(it.closed, 1);
    shouldBe(res, 42);

    let syncClosed = 0;
    let syncIt = {
        [Symbol.iterator]() {
            return {
                next() { return { done: false, value: 1 }; },
                return() { syncClosed++; return { done: true }; },
            };
        },
    };
    function* gen() {
        for (var v of syncIt) {
            using u = d1;
            let q = 1;
            (() => q);
            yield v;
        }
    }
    let g = gen();
    shouldBe(g.next().value, 1);
    shouldBe(g.return(99).value, 99);
    shouldBe(syncClosed, 1);
    shouldBe(d1.disposed, 1);
}

shouldBe(errors.length, 0);
