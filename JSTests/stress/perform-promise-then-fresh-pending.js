function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${expected}, got ${actual}`);
}

// 1. Long chain of fresh pending promises (.then and .catch)
function longChain(x) {
    return Promise.resolve(x)
        .then(v => v + 1)
        .then(v => v + 2)
        .then(v => v + 3)
        .then(v => v + 4)
        .then(v => v + 5)
        .catch(() => -1);
}
noInline(longChain);

// 2. Branching: two .then() calls on the SAME fresh pending promise must both fire
function branchSamePromise(x, out) {
    const p = Promise.resolve(x).then(v => v * 2);
    const a = p.then(v => { out[0] = v + 1; return out[0]; });
    const b = p.then(v => { out[1] = v + 2; return out[1]; });
    return Promise.all([a, b]);
}
noInline(branchSamePromise);

// 3. Helper attaches reaction to fresh pending promise before caller does
function attachExtra(p, out) {
    p.then(v => { out[0] = v + 10; });
}
noInline(attachExtra);

function escapeThenChain(x, out) {
    const p = Promise.resolve(x).then(v => v + 1);
    attachExtra(p, out);
    return p.then(v => { out[1] = v + 20; return v + 20; });
}
noInline(escapeThenChain);

// 4. Rejection propagates through fresh pending chain to .catch
function rejectChain(x) {
    return Promise.resolve(x)
        .then(v => { throw v + 1; })
        .then(v => v + 100)
        .then(v => v + 200)
        .catch(e => e * 3);
}
noInline(rejectChain);

let done = false;
const iterations = Math.min(testLoopCount, 10000);
(async function main() {
    const out1 = [0, 0];
    const out2 = [0, 0];
    for (let i = 0; i < iterations; ++i) {
        const r1 = longChain(i);
        const r2 = branchSamePromise(i, out1);
        const r3 = escapeThenChain(i, out2);
        const r4 = rejectChain(i);
        if (i === iterations - 1) {
            shouldBe(await r1, i + 15);
            const [a, b] = await r2;
            shouldBe(a, i * 2 + 1);
            shouldBe(b, i * 2 + 2);
            shouldBe(out1[0], i * 2 + 1);
            shouldBe(out1[1], i * 2 + 2);
            shouldBe(await r3, i + 21);
            shouldBe(out2[0], i + 11);
            shouldBe(out2[1], i + 21);
            shouldBe(await r4, (i + 1) * 3);
        }
    }
    done = true;
})();
drainMicrotasks();
shouldBe(done, true);
