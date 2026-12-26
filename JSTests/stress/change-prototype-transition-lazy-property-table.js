function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`Expected ${String(expected)} but got ${String(actual)}`);
}

const TransitionKindPropertyDeletion = 2;
const TransitionKindChangePrototype = 16;
const MaxTransitionLength = 128;

function makeTarget() {
    let fn = function () { return 42; };
    Object.defineProperty(fn, "length", {
        get() { return 7; },
        configurable: true,
    });
    return fn;
}

function addKeyed(obj, count) {
    for (let i = 0; i < count; ++i)
        obj["k" + i] = i;
}
noInline(addKeyed);
noDFG(addKeyed);

function assertChainedSetPrototype(obj, proto) {
    let beforeLen = $vm.getStructureTransitionList(obj).length;
    Object.setPrototypeOf(obj, proto);
    let after = $vm.getStructureTransitionList(obj);
    shouldBe(after.length, beforeLen + 5);
    shouldBe(after[after.length - 1], TransitionKindChangePrototype);
}

function assertPinnedSetPrototype(obj, proto) {
    Object.setPrototypeOf(obj, proto);
    let list = $vm.getStructureTransitionList(obj);
    shouldBe(list.length, 5);
    shouldBe(list[4], TransitionKindChangePrototype);
}

function testLazyChainingAndPinning() {
    let fn = makeTarget();
    assertChainedSetPrototype(fn, { inherited: 1, shared: 2 });
    shouldBe(fn.length, 7);
    shouldBe(fn.inherited, 1);
    shouldBe(fn.shared, 2);
    shouldBe(fn.missingProp, undefined);

    assertPinnedSetPrototype(fn, { inherited: 3, shared: 6 });
    shouldBe(fn.length, 7);
    shouldBe(fn.inherited, 3);
    shouldBe(fn.shared, 6);

    let obj = { a: 1 };
    assertChainedSetPrototype(obj, { b: 2 });
    assertPinnedSetPrototype(obj, Object.prototype);
    shouldBe(obj.a, 1);
    shouldBe(obj.b, undefined);

    let objToNull = { a: 1 };
    assertChainedSetPrototype(objToNull, { b: 2 });
    assertPinnedSetPrototype(objToNull, null);
    shouldBe(objToNull.a, 1);
    shouldBe(objToNull.toString, undefined);

    let arr = [];
    arr.x = 1;
    assertChainedSetPrototype(arr, { y: 2 });
    shouldBe(arr.x, 1);
    shouldBe(arr.y, 2);

    let nullObj = Object.create(null);
    nullObj.a = 5;
    assertChainedSetPrototype(nullObj, { b: 6 });
    shouldBe(nullObj.a, 5);
    shouldBe(nullObj.b, 6);

    let empty = {};
    assertPinnedSetPrototype(empty, { p: 1 });
    shouldBe(empty.p, 1);
    assertPinnedSetPrototype(empty, { p: 2 });
    shouldBe(empty.p, 2);
    empty.own = 9;
    shouldBe(empty.own, 9);
    shouldBe(empty.p, 2);

    let obj2 = { x: 10, y: 20 };
    assertChainedSetPrototype(obj2, null);
    shouldBe(obj2.x, 10);
    shouldBe(obj2.y, 20);
    shouldBe(obj2.toString, undefined);
    shouldBe(Object.keys(obj2).join(","), "x,y");
}
noInline(testLazyChainingAndPinning);

const primordialCycle = [null, Object.prototype, Function.prototype, Array.prototype];

function testOverflowPinning() {
    // Defer own-property lookups until after overflow so copyPropertyTableForPinning() materializes the chain.
    let overflowFn = makeTarget();
    let thief = makeTarget();
    thief.stolen = 1;
    let prevLen = $vm.getStructureTransitionList(overflowFn).length;
    let didReset = false;
    for (let i = 0; i < 160; ++i) {
        Object.setPrototypeOf(overflowFn, primordialCycle[i & 3]);
        let list = $vm.getStructureTransitionList(overflowFn);
        if (list.length > MaxTransitionLength * 5)
            throw new Error(`Transition list exceeded s_maxTransitionLength: ${list.length / 5}`);
        if (list.length === 5) {
            shouldBe(prevLen, MaxTransitionLength * 5);
            didReset = true;
        } else
            shouldBe(list.length, prevLen + 5);
        shouldBe(list[list.length - 1], TransitionKindChangePrototype);
        prevLen = list.length;
    }
    shouldBe(didReset, true);
    shouldBe(overflowFn.length, 7);

    overflowFn.added = 123;
    shouldBe(overflowFn.added, 123);
    shouldBe(overflowFn.length, 7);
    let beforeDeleteLen = $vm.getStructureTransitionList(overflowFn).length;
    delete overflowFn.added;
    let afterDelete = $vm.getStructureTransitionList(overflowFn);
    shouldBe(afterDelete.length, beforeDeleteLen + 5);
    shouldBe(afterDelete[afterDelete.length - 1], TransitionKindPropertyDeletion);
    shouldBe(overflowFn.added, undefined);
    shouldBe(overflowFn.length, 7);
}
noInline(testOverflowPinning);

function testFreshPrototypesWithPolyProto(count) {
    let base = { __flags: { ok: true }, tag: 99 };
    for (let i = 0; i < count; ++i) {
        let fn = makeTarget();
        let proto = Object.create(base);
        proto.call = Function.prototype.call;
        proto.apply = Function.prototype.apply;
        Object.setPrototypeOf(fn, proto);
        shouldBe(fn.__flags.ok, true);
        shouldBe(fn.tag, 99);
        shouldBe(fn.length, 7);
        shouldBe(fn.nonExistent, undefined);
    }
}
noInline(testFreshPrototypesWithPolyProto);

function testDictionarySetPrototypeHot(p) {
    let uncacheable = $vm.toUncacheableDictionary({ a: 1, b: 2, c: 3 });
    assertPinnedSetPrototype(uncacheable, p);
    delete uncacheable.b;
    uncacheable.e = 5;
    $vm.flattenDictionaryObject(uncacheable);
    shouldBe(uncacheable.a, 1);
    shouldBe(uncacheable.b, undefined);
    shouldBe(uncacheable.c, 3);
    shouldBe(uncacheable.d, 4);
    shouldBe(uncacheable.e, 5);
}
noInline(testDictionarySetPrototypeHot);

function testDictionariesAndGC() {
    let p = { d: 4 };

    let cacheable = $vm.toCacheableDictionary({ a: 1, b: 2, c: 3 });
    assertPinnedSetPrototype(cacheable, p);
    shouldBe(cacheable.a, 1);
    shouldBe(cacheable.d, 4);
    assertPinnedSetPrototype(cacheable, null);
    shouldBe(cacheable.a, 1);
    shouldBe(cacheable.toString, undefined);

    let emptyDict = $vm.toUncacheableDictionary({});
    assertPinnedSetPrototype(emptyDict, p);
    emptyDict.x = 1;
    delete emptyDict.x;
    $vm.flattenDictionaryObject(emptyDict);
    shouldBe(emptyDict.x, undefined);
    shouldBe(emptyDict.d, 4);

    let natural = {};
    addKeyed(natural, 140);
    delete natural.k50;
    assertPinnedSetPrototype(natural, p);

    let uncacheable = $vm.toUncacheableDictionary({ a: 1, b: 2, c: 3 });
    assertPinnedSetPrototype(uncacheable, p);

    let flat = $vm.toCacheableDictionary({ a: 1, b: 2, c: 3 });
    $vm.flattenDictionaryObject(flat);
    assertPinnedSetPrototype(flat, p);

    fullGC();

    delete natural.k60;
    natural.extra = 77;
    $vm.flattenDictionaryObject(natural);
    shouldBe(natural.k0, 0);
    shouldBe(natural.k50, undefined);
    shouldBe(natural.k60, undefined);
    shouldBe(natural.k139, 139);
    shouldBe(natural.extra, 77);
    shouldBe(natural.d, 4);

    delete uncacheable.b;
    uncacheable.e = 5;
    $vm.flattenDictionaryObject(uncacheable);
    shouldBe(uncacheable.a, 1);
    shouldBe(uncacheable.b, undefined);
    shouldBe(uncacheable.c, 3);
    shouldBe(uncacheable.d, 4);
    shouldBe(uncacheable.e, 5);

    shouldBe(flat.a, 1);
    shouldBe(flat.b, 2);
    shouldBe(flat.c, 3);
    shouldBe(flat.d, 4);
}
noInline(testDictionariesAndGC);

function testLiveGCRematerialization() {
    let a = { x: 1, y: 2, z: 3 };
    Object.defineProperty(a, "x", { writable: false });
    delete a.y;

    // Steal the pre-ChangePrototype structure's PropertyTable with a sibling transition.
    let sibling = { x: 10, y: 20, z: 30 };
    Object.defineProperty(sibling, "x", { writable: false });
    delete sibling.y;
    sibling.stolen = 1;

    Object.setPrototypeOf(a, null);
    Object.setPrototypeOf(a, Function.prototype);
    Object.setPrototypeOf(a, { inherited: 42 });
    let aList = $vm.getStructureTransitionList(a);
    shouldBe(aList.length > 5, true);
    shouldBe(aList[aList.length - 1], TransitionKindChangePrototype);

    let b = makeTarget();
    Object.setPrototypeOf(b, null);
    Object.setPrototypeOf(b, { tag: 77 });
    let bList = $vm.getStructureTransitionList(b);
    shouldBe(bList.length > 5, true);
    shouldBe(bList[bList.length - 1], TransitionKindChangePrototype);

    fullGC();

    shouldBe($vm.getConcurrently(a, "x"), 1);
    shouldBe($vm.getConcurrently(a, "y"), 0);
    shouldBe($vm.getConcurrently(a, "z"), 1);
    shouldBe($vm.getConcurrently(b, "length"), 1);
    shouldBe($vm.getConcurrently(b, "missing"), 0);

    shouldBe(a.x, 1);
    shouldBe(a.y, undefined);
    shouldBe(a.z, 3);
    shouldBe(a.inherited, 42);
    let descX = Object.getOwnPropertyDescriptor(a, "x");
    shouldBe(descX.value, 1);
    shouldBe(descX.writable, false);
    shouldBe(descX.enumerable, true);
    shouldBe(descX.configurable, true);
    shouldBe(Object.keys(a).join(","), "x,z");

    shouldBe(b.length, 7);
    shouldBe(b.tag, 77);

    Object.defineProperty(a, "z", { enumerable: false, writable: false });
    let descZ = Object.getOwnPropertyDescriptor(a, "z");
    shouldBe(descZ.value, 3);
    shouldBe(descZ.enumerable, false);
    shouldBe(descZ.writable, false);
    shouldBe(Object.keys(a).join(","), "x");

    a.w = 4;
    shouldBe(a.w, 4);
    delete a.w;
    shouldBe(a.w, undefined);

    fullGC();

    shouldBe(a.x, 1);
    shouldBe(a.y, undefined);
    shouldBe(a.z, 3);
    shouldBe(a.inherited, 42);
    shouldBe(Object.getOwnPropertyDescriptor(a, "z").enumerable, false);
}
noInline(testLiveGCRematerialization);

testLazyChainingAndPinning();

const overflowRounds = Math.max(1, Math.min(4, Math.floor(testLoopCount / 2500)));
for (let i = 0; i < overflowRounds; ++i)
    testOverflowPinning();

testFreshPrototypesWithPolyProto(Math.max(1, Math.floor(testLoopCount / 5)));

const dictProto = { d: 4 };
const dictRounds = Math.max(1, Math.floor(testLoopCount / 10));
for (let i = 0; i < dictRounds; ++i)
    testDictionarySetPrototypeHot(dictProto);

testDictionariesAndGC();
testLiveGCRematerialization();
