//@ runDefault

// Registrations are grouped per unregister token. Exercise tokens guarding one registration (inline)
// and several (out-of-line) across live-to-dead migration, unregister(), token death, and cleanup.

function assert(condition, message)
{
    if (!condition)
        throw new Error(message);
}

function registrationCount(i) { return (i % 3) + 1; }
function usesSeparateToken(i) { return i % 5; }
function total(registry) { return finalizationRegistryLiveCount(registry) + finalizationRegistryDeadCount(registry); }

function createCleanupTracker(prefix, shouldAccept)
{
    const delivered = new Set();
    const seenCounts = new Set();
    const registry = new FinalizationRegistry((holdings) => {
        assert(typeof holdings === "string", prefix + ": holdings should remain a string");
        assert(holdings.startsWith(prefix + "-"), prefix + ": unexpected holdings " + holdings);
        const parts = holdings.slice(prefix.length + 1).split("-");
        assert(parts.length === 2, prefix + ": malformed holdings " + holdings);
        const i = Number(parts[0]);
        const j = Number(parts[1]);
        assert(Number.isInteger(i) && Number.isInteger(j), prefix + ": non-integer indices in " + holdings);
        assert(j >= 0 && j < registrationCount(i), prefix + ": out-of-range registration index in " + holdings);
        if (shouldAccept)
            assert(shouldAccept(i, j), prefix + ": unexpected delivery for " + holdings);
        assert(!delivered.has(holdings), prefix + ": duplicate delivery for " + holdings);
        delivered.add(holdings);
        seenCounts.add(registrationCount(i));
    });
    return { registry, delivered, seenCounts };
}

function assertDeliveredAllSizes(tracker, expectedTotal, label)
{
    assert(tracker.seenCounts.has(1), label + ": should deliver 1-registration inline holdings");
    assert(tracker.seenCounts.has(2), label + ": should deliver 2-registration holdings");
    assert(tracker.seenCounts.has(3), label + ": should deliver 3-registration holdings");
    assert(tracker.delivered.size + total(tracker.registry) === expectedTotal, label + ": delivered plus remaining count mismatch");
}

const tokenCount = 300;
const mixed = createCleanupTracker("mixed", (i, j) => !usesSeparateToken(i) && j > 0);
const tokens = [];
const keptTargets = [];

let expectedTotal = 0;
let maxSelfTokenDead = 0;
(function () {
    for (let i = 0; i < tokenCount; ++i) {
        let token = { token: i };
        tokens.push(token);
        for (let j = 0; j < registrationCount(i); ++j) {
            let target = { target: i, j };
            // Only the first target of every token stays alive.
            if (!j)
                keptTargets.push(target);
            else if (!usesSeparateToken(i))
                ++maxSelfTokenDead;
            mixed.registry.register(target, "mixed-" + i + "-" + j, usesSeparateToken(i) ? token : target);
            ++expectedTotal;
        }
    }
})();
assert(total(mixed.registry) === expectedTotal, "registrations before gc");

gc();
assert(total(mixed.registry) === expectedTotal, "registrations after gc");
assert(finalizationRegistryLiveCount(mixed.registry) >= tokenCount, "every kept target should still be registered");
const deadAfterGC = finalizationRegistryDeadCount(mixed.registry);
assert(deadAfterGC > maxSelfTokenDead, "separate-token registrations should migrate into dead table");

// Unregistering a token drops its live and its pending dead registrations together.
for (let i = 0; i < tokenCount; i += 2) {
    if (!usesSeparateToken(i))
        continue;
    assert(mixed.registry.unregister(tokens[i]), "token " + i + " should still guard registrations");
    assert(!mixed.registry.unregister(tokens[i]), "token " + i + " should guard nothing after unregister()");
    expectedTotal -= registrationCount(i);
    assert(total(mixed.registry) === expectedTotal, "registrations after unregistering token " + i);
}
assert(finalizationRegistryDeadCount(mixed.registry) < deadAfterGC, "unregistering tokens should drop dead entries");

// A live target that is its own token still unregisters.
for (let i = 0; i < tokenCount; i += 5) {
    assert(mixed.registry.unregister(keptTargets[i]), "target " + i + " should unregister itself");
    expectedTotal -= 1;
}
assert(total(mixed.registry) === expectedTotal, "registrations after unregistering targets");

gc();
assert(total(mixed.registry) === expectedTotal, "registrations after the second gc");
for (let i = 1; i < tokenCount; i += 2) {
    if (!usesSeparateToken(i))
        continue;
    assert(mixed.registry.unregister(tokens[i]), "token " + i + " should still guard registrations after the second gc");
    expectedTotal -= registrationCount(i);
}
assert(total(mixed.registry) === expectedTotal, "registrations at the end");

const groupTokenCount = 90;

// Tokens with no kept targets empty their live buckets while staying live, exercising dead-only unregister() and cleanup drain.
const allDead = createCleanupTracker("all-dead", (i) => (i % 2) === 1);
const allDeadTokens = [];
let allDeadExpectedTotal = 0;
(function () {
    for (let i = 0; i < groupTokenCount; ++i) {
        let token = { token: i };
        allDeadTokens.push(token);
        for (let j = 0; j < registrationCount(i); ++j) {
            allDead.registry.register({ target: i, j }, "all-dead-" + i + "-" + j, token);
            ++allDeadExpectedTotal;
        }
    }
})();
assert(total(allDead.registry) === allDeadExpectedTotal, "all-dead before gc");

gc();
assert(total(allDead.registry) === allDeadExpectedTotal, "all-dead after gc");
const allDeadAfterGC = finalizationRegistryDeadCount(allDead.registry);
assert(allDeadAfterGC > 0, "all-dead targets should migrate to dead table");
assert(finalizationRegistryLiveCount(allDead.registry) < allDeadExpectedTotal, "all-dead live buckets should empty");

for (let i = 0; i < groupTokenCount; i += 2) {
    assert(allDead.registry.unregister(allDeadTokens[i]), "all-dead token " + i + " should unregister pending dead entries");
    assert(!allDead.registry.unregister(allDeadTokens[i]), "all-dead token " + i + " should guard nothing after unregister()");
    allDeadExpectedTotal -= registrationCount(i);
    assert(total(allDead.registry) === allDeadExpectedTotal, "all-dead after unregistering token " + i);
}
assert(finalizationRegistryDeadCount(allDead.registry) < allDeadAfterGC, "all-dead unregister should reduce dead count");

gc();
assert(total(allDead.registry) === allDeadExpectedTotal, "all-dead after second gc");

// Targets die on the first gc while tokens are live, then tokens die on the second gc to exercise dead-bucket pruning.
const prunedDead = createCleanupTracker("pruned-dead");
let prunedDeadExpectedTotal = 0;
let prunedDeadAfterGC1 = 0;
(function () {
    const prunedTokens = [];
    (function () {
        for (let i = 0; i < groupTokenCount; ++i) {
            let token = { token: i };
            prunedTokens.push(token);
            for (let j = 0; j < registrationCount(i); ++j) {
                prunedDead.registry.register({ target: i, j }, "pruned-dead-" + i + "-" + j, token);
                ++prunedDeadExpectedTotal;
            }
        }
    })();
    gc();
    prunedDeadAfterGC1 = finalizationRegistryDeadCount(prunedDead.registry);
    assert(prunedDeadAfterGC1 > 0, "pruned-dead targets should be dead while tokens stay live");
    assert(total(prunedDead.registry) === prunedDeadExpectedTotal, "pruned-dead after first gc");
    prunedTokens.length = 0;
})();

gc();
assert(finalizationRegistryDeadCount(prunedDead.registry) >= prunedDeadAfterGC1, "pruned dead holdings should survive token death");
assert(total(prunedDead.registry) === prunedDeadExpectedTotal, "pruned-dead after second gc");
for (let i = 0; i < 200; ++i)
    assert(!prunedDead.registry.unregister({}), "unregister() matched a freshly allocated object after token pruning");
assert(total(prunedDead.registry) === prunedDeadExpectedTotal, "pruned dead holdings should remain pending");

// Tokens die while their targets remain alive, migrating live registrations into the no-unregister list.
const liveTokenDied = createCleanupTracker("live-token-died");
const liveTokenDiedTargets = [];
let liveTokenDiedExpectedTotal = 0;
(function () {
    for (let i = 0; i < groupTokenCount; ++i) {
        let token = { token: i };
        for (let j = 0; j < registrationCount(i); ++j) {
            let target = { target: i, j };
            liveTokenDiedTargets.push(target);
            liveTokenDied.registry.register(target, "live-token-died-" + i + "-" + j, token);
            ++liveTokenDiedExpectedTotal;
        }
    }
})();

gc();
assert(finalizationRegistryLiveCount(liveTokenDied.registry) === liveTokenDiedExpectedTotal, "live registrations should survive token death");
assert(finalizationRegistryDeadCount(liveTokenDied.registry) === 0, "kept targets should stay live after token death");

liveTokenDiedTargets.length = 0;
gc();
assert(finalizationRegistryDeadCount(liveTokenDied.registry) > 0, "migrated targets should die after release");
assert(total(liveTokenDied.registry) === liveTokenDiedExpectedTotal, "migrated registrations after target death");

setTimeout(() => {
    assert(allDeadTokens.length === groupTokenCount, "all-dead tokens should stay rooted through cleanup");
    assert(mixed.delivered.size + total(mixed.registry) === expectedTotal, "mixed: delivered plus remaining count mismatch");
    assertDeliveredAllSizes(allDead, allDeadExpectedTotal, "all-dead");
    assertDeliveredAllSizes(prunedDead, prunedDeadExpectedTotal, "pruned-dead");
    assertDeliveredAllSizes(liveTokenDied, liveTokenDiedExpectedTotal, "live-token-died");
}, 0);
