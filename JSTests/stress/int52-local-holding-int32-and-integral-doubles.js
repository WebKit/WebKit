function shouldBe(actual, expected, what) {
    if (!Object.is(actual, expected))
        throw new Error(what + ": expected " + expected + " but got " + actual);
}

// `d` holds int32s and doubles read from a double array, and is used as a number.
function lastWord(words, n) {
    let s = 0;
    let d = 0;
    for (let c = 0; c < n; c++) {
        if (c & 1)
            d = words[c & 7];
        else
            d = (s >>> 3) | 0;
        s = s + d;
    }
    return d;
}
noInline(lastWord);

function sum(words, n) {
    let s = 0;
    let d = 0;
    for (let c = 0; c < n; c++) {
        if (c & 1)
            d = words[c & 7];
        else
            d = (s >>> 3) | 0;
        s = s + d;
    }
    return s;
}
noInline(sum);

function reference(words, n, wantSum) {
    let s = 0;
    let d = 0;
    for (let c = 0; c < n; c++) {
        if (c & 1)
            d = words[c & 7];
        else
            d = (s >>> 3) | 0;
        s = s + d;
    }
    return wantSum ? s : d;
}
noDFG(reference);

// The only use of `d` that observes -0 is reached after an OSR exit.
function divideByLastWord(words, n, object, cold) {
    let d = 0;
    let s = 0;
    for (let i = 0; i < n; ++i) {
        if (i & 1)
            d = (d + 1) | 0;
        else
            d = words[i];
        s = s + d;
        if (cold && i == n - 1) {
            const t = object.p;
            return t + 1 / d;
        }
    }
    return s < 1e15;
}
noInline(divideByLastWord);

const words = [0.5, 2, 3, 1097364144128, -4, 5, 6, 7];
words[0] = 1;

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(lastWord(words, 24), reference(words, 24, false), "lastWord int-valued doubles");
    shouldBe(sum(words, 24), reference(words, 24, true), "sum int-valued doubles");
}

const tricky = [0.5, -0, NaN, 2 ** 52, -(2 ** 53), Infinity, -Infinity, 2 ** 51 - 1, -(2 ** 51), 1e300];
for (let i = 0; i < testLoopCount / 50; ++i) {
    for (const t of tricky) {
        const arr = words.slice();
        arr[7] = t;
        shouldBe(lastWord(arr, 16), reference(arr, 16, false), "lastWord tricky " + t);
        shouldBe(sum(arr, 16), reference(arr, 16, true), "sum tricky " + t);
    }
    shouldBe(lastWord(words, 24), reference(words, 24, false), "lastWord int-valued doubles again");
}

const integralWords = [0.5, 1, 2, 3, 4, 5, 6, 7, 8];
integralWords[0] = 10;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(divideByLastWord(integralWords, 9, null, false), true, "divideByLastWord warm-up");
const negativeZeroWords = integralWords.slice();
negativeZeroWords[8] = -0;
shouldBe(divideByLastWord(negativeZeroWords, 9, { p: 0 }, true), -Infinity, "divideByLastWord -0");

function lastWordBoxed(words, n) {
    let s = 0;
    let d = 0;
    for (let c = 0; c < n; c++) {
        if (c & 1)
            d = words[c & 7];
        else
            d = (s >>> 3) | 0;
        s = s + d;
    }
    return d;
}
noInline(lastWordBoxed);

const boxedWords = [{}, 1097364144128, 3, 1097364144128, -4, 1097364144128, 6, 1097364144128];
boxedWords[0] = 1;
for (let i = 0; i < testLoopCount; ++i)
    shouldBe(lastWordBoxed(boxedWords, 24), reference(boxedWords, 24, false), "lastWordBoxed warm-up");
for (let i = 0; i < testLoopCount / 50; ++i) {
    for (const t of tricky) {
        const arr = boxedWords.slice();
        arr[7] = t;
        shouldBe(lastWordBoxed(arr, 16), reference(arr, 16, false), "lastWordBoxed tricky " + t);
    }
    shouldBe(lastWordBoxed(boxedWords, 24), reference(boxedWords, 24, false), "lastWordBoxed integral again");
}
