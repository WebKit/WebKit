//@ $skipModes << :lockdown

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + String(actual) + " expected: " + String(expected));
}

function collect(...args) {
    return args;
}

function Collect(...args) {
    this.args = args;
}

function test() {
    shouldBe($vm.indexingMode([1, 2, 3]), "CopyOnWriteArrayWithInt32");
    shouldBe($vm.indexingMode([1, 2, 1e3]), "CopyOnWriteArrayWithInt32");
    shouldBe($vm.indexingMode([1.0, 2, 3]), "CopyOnWriteArrayWithDouble");
    shouldBe($vm.indexingMode([1, 2, 1.5e3]), "CopyOnWriteArrayWithDouble");
    shouldBe($vm.indexingMode([1.0 , 2, 3]), "CopyOnWriteArrayWithDouble");
    shouldBe($vm.indexingMode([1.0, 2, -3]), "CopyOnWriteArrayWithDouble");
    shouldBe($vm.indexingMode([-1.0, 2, 3]), "CopyOnWriteArrayWithDouble");
    shouldBe($vm.indexingMode([1.0, null]), "CopyOnWriteArrayWithContiguous");

    let a = [1.0, 2, 3];
    shouldBe(a[0], 1);
    shouldBe(a[2], 3);
    a[0] = 4;
    shouldBe(a[0], 4);

    let b = [1.0, null, 2.0];
    shouldBe(b[0], 1);
    shouldBe(b[1], null);
    shouldBe(b[2], 2);

    let d = collect.apply(null, [1.0, 2, null]);
    shouldBe(d[0], 1);
    shouldBe(d[1], 2);
    shouldBe(d[2], null);

    let e = Reflect.construct(Collect, [1.0, 2.5, null]).args;
    shouldBe(e[0], 1);
    shouldBe(e[1], 2.5);
    shouldBe(e[2], null);
}
noInline(test);

for (let i = 0; i < testLoopCount; ++i)
    test();
