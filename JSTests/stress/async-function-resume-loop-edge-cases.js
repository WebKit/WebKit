function check(actual, expected, what) {
    if (actual !== expected)
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

// 1. A body that throws while later resumptions are queued: its promise rejects and later ones still run.
{
    let log = [];
    async function throwsFirst(id) {
        await 0;
        log.push("throw-" + id);
        throw new Error("boom-" + id);
    }
    async function runsAfter(id) {
        await 0;
        log.push("ok-" + id);
        await 1;
        log.push("ok2-" + id);
        return id;
    }

    for (let i = 0; i < 200; ++i) {
        log = [];
        throwsFirst("a").catch(e => log.push("caught-" + e.message));
        runsAfter("b").then(v => log.push("done-" + v));
        throwsFirst("c").catch(e => log.push("caught-" + e.message));
        runsAfter("d").then(v => log.push("done-" + v));
        drainMicrotasks();
        check(
            log.join(","),
            "throw-a,ok-b,throw-c,ok-d,caught-boom-a,ok2-b,caught-boom-c,ok2-d,done-b,done-d",
            "throw with queued resumptions iteration " + i
        );
    }
}

// 2. More distinct async functions than the polymorphic call limit, through one drain (virtual call).
{
    let functions = [];
    for (let i = 0; i < 24; ++i)
        functions.push(new Function("results", `return (async function f${i}() { let x = await ${i}; let y = await (x + 1); results[${i}] = y; })();`));

    for (let iter = 0; iter < 50; ++iter) {
        let results = new Array(24);
        for (let i = 0; i < 24; ++i)
            functions[i](results);
        drainMicrotasks();
        for (let i = 0; i < 24; ++i)
            check(results[i], i + 1, "virtual call fn " + i + " iter " + iter);
    }
}

// 3. GC between resumptions where earlier body functions become unreachable (reconciling CallLinkInfo).
{
    // Fresh realm so its CallLinkInfo starts in Init -> Monomorphic -> Polymorphic.
    function runGCReconcileTest(count) {
        let realm = createGlobalObject();
        let makeAndRun = realm.Function("count", "gcFn", `
            let results = [];
            for (let round = 0; round < 6; ++round) {
                let fns = [];
                for (let i = 0; i < count; ++i)
                    fns.push(new Function("results", "return (async function () { let v = await " + (round * 10 + i) + "; let w = await (v + 1); results.push(w); })();"));
                for (let i = 0; i < count; ++i)
                    fns[i](results);
                fns = null;
                drainMicrotasks();
                gcFn();
            }
            return results.join(",");
        `);
        let expected = [];
        for (let round = 0; round < 6; ++round) {
            for (let i = 0; i < count; ++i)
                expected.push(round * 10 + i + 1);
        }
        check(makeAndRun(count, fullGC), expected.join(","), "fullGC reconcile count=" + count);
        check(makeAndRun(count, edenGC), expected.join(","), "edenGC reconcile count=" + count);
    }
    runGCReconcileTest(2);
    runGCReconcileTest(5);
}

// 4. Cross-realm reaction queued on a fresh realm A resuming an async function from realm B,
//    followed immediately by another async function from realm A.
{
    let realmA = createGlobalObject();
    let realmB = createGlobalObject();
    let awaitForeignPromise = realmB.Function("p", "log", `
        return (async function () {
            let v = await p;
            log.push("B:" + v);
            let w = await (v + 1);
            log.push("B2:" + w);
            return w;
        })();
    `);

    let runCrossRealm = realmA.Function("realmBPromise", "awaitForeignPromise", `
        async function localAsync(log, tag) {
            let v = await tag;
            log.push("A:" + v);
            let w = await (v + "2");
            log.push("A2:" + w);
            return w;
        }

        let log = [];
        let resolveForeign;
        let foreignPromise = new Promise(r => resolveForeign = r);
        foreignPromise.constructor = realmBPromise;
        awaitForeignPromise(foreignPromise, log);
        resolveForeign(10);
        localAsync(log, "x");
        localAsync(log, "y");
        drainMicrotasks();
        return log.join(",");
    `);

    for (let i = 0; i < 100; ++i) {
        check(
            runCrossRealm(realmB.Promise, awaitForeignPromise),
            "B:10,A:x,A:y,B2:11,A2:x2,A2:y2",
            "cross-realm reaction iter " + i
        );
    }
}

// 5. Promise[Symbol.species] watchpoint: inflated (watched by JIT) and invalidated.
{
    let realm = createGlobalObject();
    let result = realm.Function(`
        let log = [];
        function warmThen(p) {
            return p.then(x => x + 1);
        }
        let base = Promise.resolve(1);
        for (let i = 0; i < 2000; ++i)
            warmThen(base);
        drainMicrotasks();

        async function runBatch(tag) {
            let a = await Promise.resolve(1);
            let b = await Promise.resolve(a + 1);
            log.push(tag + ":" + b);
        }

        // Watchpoint inflated (fat) and still watched.
        for (let i = 0; i < 50; ++i) {
            runBatch("w" + i);
            runBatch("x" + i);
            drainMicrotasks();
        }

        // Now invalidate Promise[Symbol.species].
        let speciesGets = 0;
        Object.defineProperty(Promise, Symbol.species, {
            get() {
                ++speciesGets;
                return Promise;
            }
        });
        log = [];
        runBatch("s1");
        runBatch("s2");
        drainMicrotasks();
        return log.join(",") + "|species=" + speciesGets;
    `)();
    check(result, "s1:2,s2:2|species=0", "promise species watchpoint");
}

// 6. Nested drainMicrotasks() inside an async body followed by a throw from the outer body.
{
    let log = [];
    async function inner(tag) {
        await 0;
        log.push(tag + "1");
        await 1;
        log.push(tag + "2");
    }
    async function outerDrainsThenThrows(value) {
        await 0;
        log.push("A-before-drain");
        inner("B");
        inner("C");
        inner("D");
        drainMicrotasks();
        log.push("A-after-drain");
        throw value;
    }

    for (let i = 0; i < 100; ++i) {
        log = [];
        let caught;
        let settled = false;
        outerDrainsThenThrows("boom-" + i).catch(e => {
            settled = true;
            caught = e;
            log.push("A-caught:" + e);
        });
        inner("E");
        drainMicrotasks();
        check(settled, true, "nested drain then throw settled iter " + i);
        check(caught, "boom-" + i, "nested drain then throw value iter " + i);
        check(
            log.join(","),
            "A-before-drain,E1,B1,C1,D1,E2,B2,C2,D2,A-after-drain,A-caught:boom-" + i,
            "nested drain then throw order iter " + i
        );
    }

    // Throwing undefined after a nested drain must also reject the outer promise.
    {
        log = [];
        let settled = false;
        let caught = "sentinel";
        outerDrainsThenThrows(undefined).catch(e => {
            settled = true;
            caught = e;
        });
        inner("E");
        drainMicrotasks();
        check(settled, true, "nested drain then throw undefined settled");
        check(caught, undefined, "nested drain then throw undefined value");
    }
}
