function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

// Tests Int32 ArithMod relaxed to Unchecked under Branch and LogicalNot,
// including x % 0 (NaN -> falsy) and INT32_MIN % -1 (-0 -> falsy).
function modNot(a, b) {
    return !(a % b);
}
noInline(modNot);

function modBranch(a, b) {
    if (a % b)
        return 1;
    return 0;
}
noInline(modBranch);

// Tests shifted DataFormatInt52 Int52RepUse in Branch, LogicalNot, and ToBoolean.
function int52Branch(a, b) {
    let x = (a + a) + (b + b);
    if (x)
        return 1;
    return 0;
}
noInline(int52Branch);

function int52LogicalNot(a, b) {
    let x = (a + a) + (b + b);
    return !x;
}
noInline(int52LogicalNot);

function int52ToBoolean(a, b) {
    let x = (a + a) + (b + b);
    return Boolean(x);
}
noInline(int52ToBoolean);

// Tests StrictInt52 Int52RepUse in Branch, LogicalNot, and ToBoolean.
function strictInt52Branch(a) {
    let x = fiatInt52(a);
    if (x)
        return 1;
    return 0;
}
noInline(strictInt52Branch);

function strictInt52LogicalNot(a) {
    let x = fiatInt52(a);
    return !x;
}
noInline(strictInt52LogicalNot);

function strictInt52ToBoolean(a) {
    let x = fiatInt52(a);
    return Boolean(x);
}
noInline(strictInt52ToBoolean);

// Tests Int52 ArithMod with Int52RepUse in Branch (both taken == nextBlock and taken != nextBlock) and LogicalNot.
function int52ModBranch(a, b) {
    let r = a % b;
    if (r)
        return 1;
    return 0;
}
noInline(int52ModBranch);

function int52ModBranchNotNext(a, b) {
    let r = a % b;
    let res = 1;
    if (!r)
        res = 0;
    return res;
}
noInline(int52ModBranchNotNext);

function int52ModNot(a, b) {
    return !(a % b);
}
noInline(int52ModNot);

const p30 = 0x40000000; // 2^30 (Int32); (p30 + p30) + (p30 + p30) === 2^32 (Int52)
const big = 0x100000000; // 2^32 (Int52, zero low 32 bits)
const minInt52 = -2251799813685248; // -2^51
const maxInt52 = 2251799813685247; // 2^51 - 1
const twoPow53 = 9007199254740992; // 2^53 (outside Int52 range)

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(modNot(10, 5), true);
    shouldBe(modNot(10, 3), false);
    shouldBe(modNot(-10, 5), true);
    shouldBe(modNot(0, 0), true);
    shouldBe(modNot(5, 0), true);
    shouldBe(modNot(5, -1), true);
    shouldBe(modNot(-2147483648, -1), true);
    shouldBe(modNot(-2147483648, 2), true);
    shouldBe(modNot(-2147483647, 2), false);

    shouldBe(modBranch(10, 5), 0);
    shouldBe(modBranch(10, 3), 1);
    shouldBe(modBranch(-10, 5), 0);
    shouldBe(modBranch(0, 0), 0);
    shouldBe(modBranch(5, 0), 0);
    shouldBe(modBranch(-5, -1), 0);
    shouldBe(modBranch(-2147483648, -1), 0);

    shouldBe(int52Branch(p30, p30), 1);
    shouldBe(int52Branch(-p30, -p30), 1);
    shouldBe(int52Branch(p30, -p30), 0);

    shouldBe(int52LogicalNot(p30, p30), false);
    shouldBe(int52LogicalNot(-p30, -p30), false);
    shouldBe(int52LogicalNot(p30, -p30), true);

    shouldBe(int52ToBoolean(p30, p30), true);
    shouldBe(int52ToBoolean(-p30, -p30), true);
    shouldBe(int52ToBoolean(p30, -p30), false);

    shouldBe(strictInt52Branch(big), 1);
    shouldBe(strictInt52Branch(-big), 1);
    shouldBe(strictInt52Branch(minInt52), 1);
    shouldBe(strictInt52Branch(0), 0);

    shouldBe(strictInt52LogicalNot(big), false);
    shouldBe(strictInt52LogicalNot(-big), false);
    shouldBe(strictInt52LogicalNot(minInt52), false);
    shouldBe(strictInt52LogicalNot(0), true);

    shouldBe(strictInt52ToBoolean(big), true);
    shouldBe(strictInt52ToBoolean(-big), true);
    shouldBe(strictInt52ToBoolean(minInt52), true);
    shouldBe(strictInt52ToBoolean(0), false);

    shouldBe(int52ModBranch(big + 3, 2), 1);
    shouldBe(int52ModBranch(big * 3, big * 2), 1);
    shouldBe(int52ModBranch(-big * 3, big * 2), 1);
    shouldBe(int52ModBranch(big, 2), 0);
    shouldBe(int52ModBranch(big, 0), 0);
    shouldBe(int52ModBranch(-big, 2), 0);

    shouldBe(int52ModBranchNotNext(big * 3, big * 2), 1);
    shouldBe(int52ModBranchNotNext(-big * 3, big * 2), 1);
    shouldBe(int52ModBranchNotNext(big, 2), 0);
    shouldBe(int52ModBranchNotNext(big, 0), 0);
    shouldBe(int52ModBranchNotNext(-big, 2), 0);

    shouldBe(int52ModNot(big + 3, 2), false);
    shouldBe(int52ModNot(big * 3, big * 2), false);
    shouldBe(int52ModNot(-big * 3, big * 2), false);
    shouldBe(int52ModNot(big, 2), true);
    shouldBe(int52ModNot(big, 0), true);
    shouldBe(int52ModNot(-big, 2), true);
}

shouldBe(int52Branch(0, 0), 0);
shouldBe(int52LogicalNot(0, 0), true);
shouldBe(int52ToBoolean(0, 0), false);
shouldBe(strictInt52Branch(maxInt52), 1);
shouldBe(strictInt52LogicalNot(maxInt52), false);
shouldBe(strictInt52ToBoolean(maxInt52), true);
shouldBe(int52ModBranch(big, big + 1), 1);

// Verify OSR exit when Int52 inputs later receive -0, NaN, non-integral doubles, or out-of-range values.
shouldBe(int52Branch(-0, -0), 0);
shouldBe(int52Branch(NaN, 0), 0);
shouldBe(int52Branch(0.25, 0), 1);
shouldBe(int52Branch(twoPow53, 0), 1);

shouldBe(int52LogicalNot(-0, -0), true);
shouldBe(int52LogicalNot(NaN, 0), true);
shouldBe(int52LogicalNot(0.25, 0), false);
shouldBe(int52LogicalNot(twoPow53, 0), false);

shouldBe(int52ToBoolean(-0, -0), false);
shouldBe(int52ToBoolean(NaN, 0), false);
shouldBe(int52ToBoolean(0.25, 0), true);
shouldBe(int52ToBoolean(twoPow53, 0), true);

shouldBe(strictInt52Branch(-0), 0);
shouldBe(strictInt52Branch(NaN), 0);
shouldBe(strictInt52Branch(0.25), 1);
shouldBe(strictInt52Branch(twoPow53), 1);

shouldBe(strictInt52LogicalNot(-0), true);
shouldBe(strictInt52LogicalNot(NaN), true);
shouldBe(strictInt52LogicalNot(0.25), false);
shouldBe(strictInt52LogicalNot(twoPow53), false);

shouldBe(strictInt52ToBoolean(-0), false);
shouldBe(strictInt52ToBoolean(NaN), false);
shouldBe(strictInt52ToBoolean(0.25), true);
shouldBe(strictInt52ToBoolean(twoPow53), true);

shouldBe(int52ModBranch(-0, 2), 0);
shouldBe(int52ModBranch(NaN, 2), 0);
shouldBe(int52ModBranch(0.25, 1), 1);
shouldBe(int52ModBranch(twoPow53, big + 1), 1);

shouldBe(int52ModBranchNotNext(-0, 2), 0);
shouldBe(int52ModBranchNotNext(NaN, 2), 0);
shouldBe(int52ModBranchNotNext(0.25, 1), 1);
shouldBe(int52ModBranchNotNext(twoPow53, big + 1), 1);

shouldBe(int52ModNot(-0, 2), true);
shouldBe(int52ModNot(NaN, 2), true);
shouldBe(int52ModNot(0.25, 1), false);
shouldBe(int52ModNot(twoPow53, big + 1), false);
