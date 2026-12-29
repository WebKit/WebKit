function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function maybeThrow(shouldThrow) {
    if (shouldThrow)
        throw "boom";
}
noInline(maybeThrow);

function makeOSREntryTryCatch(count) {
    let decls = [];
    let reads = [];
    for (let i = 0; i < count; ++i) {
        decls.push(`let v${i} = base + ${i};`);
        reads.push(`v${i}`);
    }
    let last = count - 1;
    let mid = count >> 1;
    return new Function("base", "limit", "throwAt", "maybeThrow", `
        ${decls.join("\n")}
        let acc = 0;
        try {
            for (let i = 0; i < limit; ++i) {
                v0 += 1;
                v${mid} += 2;
                v${last} += 3;
                if (i === throwAt)
                    maybeThrow(true);
                acc += i;
            }
        } catch (e) {
            return (${reads.join(" + ")}) + acc;
        }
        return acc;
    `);
}

function expectedCatchResult(base, count, throwAt) {
    let initialSum = count * base + (count * (count - 1)) / 2;
    let steps = throwAt + 1;
    let updates = steps * (1 + 2 + 3);
    let acc = (throwAt * (throwAt - 1)) / 2;
    return initialSum + updates + acc;
}

function makeManyLocalsGenerator(count) {
    let decls = [];
    let reads = [];
    for (let i = 0; i < count; ++i) {
        decls.push(`let v${i} = base + ${i};`);
        reads.push(`v${i}`);
    }
    return new Function("base", "shouldThrow", `
        return (function* () {
            ${decls.join("\n")}
            try {
                let x = yield v0 + v${count - 1};
                if (shouldThrow)
                    throw x;
                return (${reads.join(" + ")}) + x;
            } catch (e) {
                return (${reads.join(" + ")}) + e;
            }
        })();
    `);
}

const counts = [70, 82, 100, 130];
const osrLimit = Math.max(2000, Math.min(50000, testLoopCount * 5));

for (let count of counts) {
    let fn = makeOSREntryTryCatch(count);
    // Hot calls to trigger DFG OSR entry inside the try loop before throwing into catch.
    for (let k = 0; k < 5; ++k)
        shouldBe(fn(3 + k, osrLimit, osrLimit - 1, maybeThrow), expectedCatchResult(3 + k, count, osrLimit - 1));

    // Warm up normal compilation and verify both non-throwing and throwing paths.
    let warmRuns = Math.max(20, Math.min(400, Math.floor(testLoopCount / 25)));
    for (let i = 0; i < warmRuns; ++i) {
        shouldBe(fn(i, 20, -1, maybeThrow), (20 * 19) / 2);
        if ((i & 7) === 0)
            shouldBe(fn(i, 20, 11, maybeThrow), expectedCatchResult(i, count, 11));
    }

    let genFactory = makeManyLocalsGenerator(count);
    let baseSum = count * 5 + (count * (count - 1)) / 2;
    for (let i = 0; i < 40; ++i) {
        let g = genFactory(5, (i & 1) === 0);
        shouldBe(g.next().value, 5 + (5 + count - 1));
        shouldBe(g.next(17).value, baseSum + 17);
    }
}
