function touch(cache, key) {
    var value = cache.get(key);
    cache.delete(key);
    cache.set(key, value);
    return value;
}
noInline(touch);

var keys = [];
var cache = new Map();
for (var i = 0; i < 1000; ++i) {
    keys.push("key-" + i);
    cache.set(keys[i], i);
}

var acc = 0;
for (var i = 0; i < 400000; ++i)
    acc += touch(cache, keys[i & 3]);
if (acc !== 600000)
    throw new Error("bad result: " + acc);
