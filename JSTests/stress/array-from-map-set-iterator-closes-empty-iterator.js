function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${expected} but got ${actual}`);
}

function test(Collection, add, kind) {
    function check(collection, iterator) {
        shouldBe(Array.from(iterator).length, 0);
        add(collection, "late");
        shouldBe(iterator.next().done, true);
    }

    {
        const collection = new Collection;
        check(collection, collection[kind]());
    }

    {
        const collection = new Collection;
        add(collection, 1);
        const iterator = collection[kind]();
        iterator.next();
        check(collection, iterator);
    }

    {
        const collection = new Collection;
        add(collection, 1);
        const iterator = collection[kind]();
        collection.delete(1);
        check(collection, iterator);
    }

    {
        const collection = new Collection;
        add(collection, 1);
        const iterator = collection[kind]();
        collection.clear();
        check(collection, iterator);
    }
}

for (const kind of ["keys", "values", "entries"]) {
    test(Map, (map, key) => map.set(key, key), kind);
    test(Set, (set, key) => set.add(key), kind);
}
