function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${String(expected)} but got ${String(actual)}`);
}

function get(map, key) { return map.get(key); }
function has(set, key) { return set.has(key); }
function removeFromMap(map, key) { return map.delete(key); }
function removeFromSet(set, key) { return set.delete(key); }
noInline(get);
noInline(has);
noInline(removeFromMap);
noInline(removeFromSet);

const pool = [];
for (let i = 0; i < 32; ++i)
    pool.push(i, i + 0.5, "key" + i, BigInt(i), Symbol(i), { });

// Three keys in the initial eight buckets collide often enough to put the deleted key at the head,
// middle and tail of a chain, and leave room to add it back without a rehash.
function test(keys, deleted) {
    const map = new Map();
    const set = new Set();
    for (let i = 0; i < keys.length; ++i) {
        map.set(keys[i], i);
        set.add(keys[i]);
    }

    shouldBe(removeFromMap(map, keys[deleted]), true);
    shouldBe(removeFromSet(set, keys[deleted]), true);
    for (let i = 0; i < keys.length; ++i) {
        shouldBe(get(map, keys[i]), i === deleted ? undefined : i);
        shouldBe(has(set, keys[i]), i !== deleted);
    }

    map.set(keys[deleted], deleted);
    set.add(keys[deleted]);
    for (let i = 0; i < keys.length; ++i) {
        shouldBe(get(map, keys[i]), i);
        shouldBe(removeFromMap(map, keys[i]), true);
        shouldBe(removeFromSet(set, keys[i]), true);
    }
    shouldBe(map.size, 0);
    shouldBe(set.size, 0);
}
noInline(test);

let seed = 1;
function random(limit) {
    seed = seed * 48271 % 2147483647;
    return seed % limit;
}

for (let i = 0; i < testLoopCount; ++i) {
    const keys = [pool[random(64)], pool[64 + random(64)], pool[128 + random(64)]];
    test(keys, i % keys.length);
}
