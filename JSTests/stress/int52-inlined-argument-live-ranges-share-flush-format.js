function shouldBe(actual, expected, what) {
    if (!Object.is(actual, expected))
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

// The incoming value of `a` comes from a double array and the reassigned one is an int32.
function observeIncoming(expected) {
    shouldBe(reassignIncoming.arguments[0], expected, "reassignIncoming.arguments[0]");
    return 0;
}
noInline(observeIncoming);

function reassignIncoming(a, i) {
    let before = 0;
    if (i & 1)
        before = a + 1;
    else
        before = a - 1;
    a = (i * 3) | 0;
    if (i & 2)
        before = before + a;
    return before + observeIncoming(a);
}

function callIncoming(incoming, n) {
    let s = 0;
    for (let i = 0; i < n; ++i)
        s = s + reassignIncoming(incoming[i & 7], i);
    return s;
}
noInline(callIncoming);

function referenceIncoming(incoming, n) {
    let s = 0;
    for (let i = 0; i < n; ++i) {
        let before = (i & 1) ? incoming[i & 7] + 1 : incoming[i & 7] - 1;
        if (i & 2)
            before = before + ((i * 3) | 0);
        s = s + before;
    }
    return s;
}
noDFG(referenceIncoming);

// The incoming value of `a` is an int32 and the reassigned one comes from a double array.
function observeReassigned(expected) {
    shouldBe(reassignReassigned.arguments[0], expected, "reassignReassigned.arguments[0]");
    return 0;
}
noInline(observeReassigned);

function reassignReassigned(a, words, i) {
    let before = 0;
    if (i & 1)
        before = a + 1;
    else
        before = a - 1;
    a = words[i & 7];
    if (i & 2)
        before = before + a;
    return before + observeReassigned(a);
}

function callReassigned(words, n) {
    let s = 0;
    for (let i = 0; i < n; ++i)
        s = s + reassignReassigned((i * 5) | 0, words, i);
    return s;
}
noInline(callReassigned);

function referenceReassigned(words, n) {
    let s = 0;
    for (let i = 0; i < n; ++i) {
        let before = (i & 1) ? ((i * 5) | 0) + 1 : ((i * 5) | 0) - 1;
        if (i & 2)
            before = before + words[i & 7];
        s = s + before;
    }
    return s;
}
noDFG(referenceReassigned);

function integralDoubles() {
    const array = [0.5, 2, 3, 1097364144128, -4, 5, 6, 7];
    array[0] = 1;
    return array;
}

function withFraction(array) {
    const result = array.slice();
    result[7] = 7.5;
    return result;
}

function run(words, what) {
    shouldBe(callIncoming(words, 8), referenceIncoming(words, 8), "callIncoming " + what);
    shouldBe(callReassigned(words, 8), referenceReassigned(words, 8), "callReassigned " + what);
}

const words = integralDoubles();
const fractionalWords = withFraction(words);

for (let i = 0; i < testLoopCount; ++i)
    run(words, "warm-up");
for (let i = 0; i < testLoopCount / 10; ++i)
    run(fractionalWords, "with a fraction");
for (let i = 0; i < testLoopCount; ++i)
    run(words, "after exits");
