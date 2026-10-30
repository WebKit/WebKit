//@ skip if $secAccel4Removed
//@ runDefault("--useDollarVM=1", "--jitPolicyScale=0")

// The DFG ObjectDefineProperty fold reads a descriptor's slots by offset. If a slot is an accessor,
// its property-table entry holds a GetterSetter cell, and reading it as a plain value would pass that
// cell to the descriptor's [[Value]] role. The fold must reject such a descriptor based on the entry's
// own attributes, even when the structure's getter/setter summary bit is stale. The null prototype
// keeps toPropertyDescriptor()'s mutator fast path out, so this exercises the fold.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: expected " + expected + " but got " + actual);
}

(function () {
    "use strict";

    const g = function () { return "SENTINEL"; };

    const DESC = Object.create(null);
    Object.defineProperty(DESC, "enumerable", { value: true, writable: true, enumerable: true, configurable: true });
    Object.defineProperty(DESC, "configurable", { value: true, writable: true, enumerable: true, configurable: true });
    Object.defineProperty(DESC, "writable", { value: true, writable: true, enumerable: true, configurable: true });
    Object.defineProperty(DESC, "value", { get: g, configurable: true });

    $vm.makeGetterSetterSummaryBitStale(DESC);

    function define(object) {
        Object.defineProperty(object, "k", DESC);
        return object;
    }

    for (let i = 0; i < testLoopCount; ++i) {
        const target = define({});
        const pd = Object.getOwnPropertyDescriptor(target, "k");
        shouldBe(typeof pd, "object");
        shouldBe("value" in pd, true);
        shouldBe(pd.value, "SENTINEL");
        shouldBe(pd.writable, true);
        shouldBe(pd.enumerable, true);
        shouldBe(pd.configurable, true);
        shouldBe(Reflect.get(target, "k"), "SENTINEL");
        shouldBe(target.k, "SENTINEL");
    }
})();
