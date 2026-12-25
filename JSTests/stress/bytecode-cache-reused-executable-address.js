//@ requireOptions("--useDollarVM=1")

// The bytecode cache maps function executables to their offset in the cache by address.
// When an executable dies, a new one can get its address and must replace the old offset.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

function check(functions, base) {
    for (let i = 0; i < functions.length; ++i)
        shouldBe(functions[i](), base + i);
}

let makeEarly = function () {
    return [
        () => 0, () => 1, () => 2, () => 3, () => 4, () => 5, () => 6, () => 7,
        () => 8, () => 9, () => 10, () => 11, () => 12, () => 13, () => 14, () => 15,
        () => 16, () => 17, () => 18, () => 19, () => 20, () => 21, () => 22, () => 23,
        () => 24, () => 25, () => 26, () => 27, () => 28, () => 29, () => 30, () => 31,
        () => 32, () => 33, () => 34, () => 35, () => 36, () => 37, () => 38, () => 39
    ];
};

function makeLate() {
    return [
        () => 1000, () => 1001, () => 1002, () => 1003, () => 1004, () => 1005, () => 1006, () => 1007,
        () => 1008, () => 1009, () => 1010, () => 1011, () => 1012, () => 1013, () => 1014, () => 1015,
        () => 1016, () => 1017, () => 1018, () => 1019, () => 1020, () => 1021, () => 1022, () => 1023,
        () => 1024, () => 1025, () => 1026, () => 1027, () => 1028, () => 1029, () => 1030, () => 1031,
        () => 1032, () => 1033, () => 1034, () => 1035, () => 1036, () => 1037, () => 1038, () => 1039
    ];
}

asyncTestStart(1);

check(makeEarly(), 0);
makeEarly = null;

$vm.deleteAllCodeWhenIdle();
setTimeout(() => {
    fullGC();
    check(makeLate(), 1000);
    asyncTestPassed();
}, 0);
