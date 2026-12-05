function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// 1. Folded CheckStructure across a clobbering call must watch ArrayWithInt32.
let shouldMutate1 = false;
function maybeConvertToDouble(arr) {
    if (shouldMutate1)
        arr[0] = 1.5;
}
noInline(maybeConvertToDouble);

function readAfterClobber(arr) {
    let first = arr[0];
    maybeConvertToDouble(arr);
    return first + arr[0];
}
noInline(readAfterClobber);

for (let i = 0; i < 1e4; ++i) {
    let a = [i & 7, 2, 3];
    a[1] = 2; // Ensure writable ArrayWithInt32.
    shouldBe(readAfterClobber(a), (i & 7) * 2);
}
shouldMutate1 = true;
{
    let a = [4, 2, 3];
    a[1] = 2;
    shouldBe(readAfterClobber(a), 5.5);
}

// 2. Merged constant array + runtime-checked Int32 array (m_arrayModes soundness).
const constIntArray = [10, 20, 30];
constIntArray[0] = 10; // Writable ArrayWithInt32.

function readMerged(cond, other) {
    let a = cond ? constIntArray : other;
    return a[0] + a[1];
}
noInline(readMerged);

for (let i = 0; i < 1e4; ++i) {
    let other = [1, 2, 3];
    other[0] = 1;
    shouldBe(readMerged((i & 1) === 0, other), (i & 1) === 0 ? 30 : 3);
}
constIntArray[0] = 10.5;
{
    let other = [1, 2, 3];
    other[0] = 1;
    shouldBe(readMerged(true, other), 30.5);
    shouldBe(readMerged(false, other), 3);
}

// 3. Narrowing { S1, S2 } via filter({ S1, S3 }) must keep watching S2.
function makeS1() { return { x1: 1 }; }
function makeS2() { return { y1: 1, y2: 2 }; }
noInline(makeS1);
noInline(makeS2);

let shouldTransitionS2 = false;
function maybeTransitionS2(o) {
    if (shouldTransitionS2)
        o.y3 = 3;
}
noInline(maybeTransitionS2);

function checkNarrowedWatched(cond, o1, o2) {
    let o = cond ? o1 : o2;
    let sum = 0;
    if (cond)
        sum += o.x1;
    else
        sum += o.y2;
    maybeTransitionS2(o);
    // If o is {x1} or {y1,y2,y3}, after clobber {S1,S2} filtered against {S1,S3} yields {S1}.
    // S2 must still be watched so transitioning S2 -> S3 invalidates this code.
    if ("x1" in o || "y3" in o)
        return sum + (o.x1 ?? o.y3);
    return sum + o.y1;
}
noInline(checkNarrowedWatched);

for (let i = 0; i < 1e4; ++i) {
    let o1 = makeS1();
    let o2 = makeS2();
    shouldBe(checkNarrowedWatched((i & 1) === 0, o1, o2), (i & 1) === 0 ? 2 : 3);
}
shouldTransitionS2 = true;
{
    let o1 = makeS1();
    let o2 = makeS2();
    shouldBe(checkNarrowedWatched(false, o1, o2), 5);
}

// 4. Loop back-edge structure check folding across a clobber.
let loopMutateAt = -1;
function maybeMutateInLoop(o, iter) {
    if (iter === loopMutateAt)
        o.extraProp = 99;
}
noInline(maybeMutateInLoop);

function loopRead(o, n) {
    let s = 0;
    for (let i = 0; i < n; ++i) {
        s += o.p;
        maybeMutateInLoop(o, i);
    }
    return s;
}
noInline(loopRead);

for (let i = 0; i < 1e4; ++i) {
    let o = { p: 3 };
    shouldBe(loopRead(o, 10), 30);
}
loopMutateAt = 5;
{
    let o = { p: 3 };
    shouldBe(loopRead(o, 10), 30);
    shouldBe(o.extraProp, 99);
}

// 5. Contradiction after clobber must still watch the pre-clobber structure.
let triggerContradiction = false;
function maybeChangeProto(o) {
    if (triggerContradiction)
        Object.setPrototypeOf(o, { q: 42 });
}
noInline(maybeChangeProto);

function readProtoAfterClobber(o) {
    let v = o.a;
    maybeChangeProto(o);
    return v + (o.q ?? 0);
}
noInline(readProtoAfterClobber);

for (let i = 0; i < 1e4; ++i) {
    let o = { a: 7 };
    shouldBe(readProtoAfterClobber(o), 7);
}
triggerContradiction = true;
{
    let o = { a: 7 };
    shouldBe(readProtoAfterClobber(o), 49);
}

// 6. GetPrototypeOf folding across a clobber.
let changeProto2 = false;
function maybeSetProto2(o) {
    if (changeProto2)
        Object.setPrototypeOf(o, Array.prototype);
}
noInline(maybeSetProto2);

function protoAfterClobber(o) {
    let a = o.k;
    maybeSetProto2(o);
    return Object.getPrototypeOf(o) === Object.prototype ? a : -a;
}
noInline(protoAfterClobber);

for (let i = 0; i < 1e4; ++i) {
    let o = { k: 5 };
    shouldBe(protoAfterClobber(o), 5);
}
changeProto2 = true;
{
    let o = { k: 5 };
    shouldBe(protoAfterClobber(o), -5);
}
