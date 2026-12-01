//@ runDefault("--useDollarVM=1", "--zeroExecutableMemoryOnFree=1", "--useConcurrentJIT=0", "--thresholdForJITAfterWarmUp=10", "--thresholdForOptimizeAfterWarmUp=100", "--thresholdForFTLOptimizeAfterWarmUp=100")
//@ runDefault("--useDollarVM=1", "--zeroExecutableMemoryOnFree=1", "--useConcurrentJIT=0", "--thresholdForJITAfterWarmUp=10", "--thresholdForOptimizeAfterWarmUp=100", "--useFTLJIT=0")

function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(message + ": expected " + JSON.stringify(expected) + " but got " + JSON.stringify(actual));
}

function testString(regExp, input) {
    return regExp.test(input);
}
noInline(testString);

function searchString(input, regExp) {
    return input.search(regExp);
}
noInline(searchString);

const warmUpRegExp = /w(\d)/;

const cases = [
    [/b(\d)c/, "xxb7cxx", 2, "7"],
    [/b(\d)c/, "xxbcxx", -1],
    [/^(?:in|do|if)$/, "do", 0, ""],
    [/^(?:in|do|if)$/, "done", -1],
    [/(\d)+/g, "ab123", 2, "3"],
    [/x(y)?z/y, "xz", 0, ""],
].map(([regExp, input, expectedIndex, expectedGroup]) =>
    ({ regExp, input, expectedIndex, expectedGroup, description: regExp + " on " + JSON.stringify(input) }));

function checkTest({ regExp, input, expectedIndex, expectedGroup, description }) {
    regExp.lastIndex = 0;
    shouldBe(testString(regExp, input), expectedIndex !== -1, "test " + description);
    if (expectedIndex !== -1)
        shouldBe(RegExp.$1, expectedGroup, "test " + description + " RegExp.$1");
}

function checkSearch({ regExp, input, expectedIndex, description }) {
    regExp.lastIndex = 0;
    shouldBe(searchString(input, regExp), expectedIndex, "search " + description);
}

let turn = 0;
function runTurn() {
    for (let i = 0; i < 1000; ++i) {
        shouldBe(testString(warmUpRegExp, "aw1"), true, "warm-up test");
        shouldBe(searchString("aw1", warmUpRegExp), 1, "warm-up search");
    }

    const searchFirst = turn & 1;
    for (const c of cases) {
        if (searchFirst)
            checkSearch(c);
        checkTest(c);
        if (!searchFirst)
            checkSearch(c);
    }

    $vm.deleteAllCodeWhenIdle();
    if (++turn < 6)
        setTimeout(runTurn, 0);
}
setTimeout(runTurn, 0);
