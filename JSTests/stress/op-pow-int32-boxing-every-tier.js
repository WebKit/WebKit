"use strict";

function shouldBe(actual, expected) {
    if (!Object.is(actual, expected))
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function shouldBeInt32(actual, expected) {
    shouldBe(actual, expected);
    if (!isInt32(actual))
        throw new Error("expected Int32 representation for: " + actual);
}
noDFG(shouldBeInt32);
noInline(shouldBeInt32);

function shouldNotBeInt32(actual, expected) {
    shouldBe(actual, expected);
    if (isInt32(actual))
        throw new Error("expected non-Int32 representation for: " + actual);
}
noDFG(shouldNotBeInt32);
noInline(shouldNotBeInt32);

function powOfTwoMinusOne(x) {
    return 2 ** (x + 1) - 1;
}
noInline(powOfTwoMinusOne);

function powInt(base, exp) {
    return base ** exp;
}
noInline(powInt);

function powOfTwoOverflow(x) {
    return 2 ** x;
}
noInline(powOfTwoOverflow);

function powOfTwoDoubleExp(x) {
    return Math.pow(2, x) + 1;
}
noInline(powOfTwoDoubleExp);

function powOfTwoNumericDoubleExp(x) {
    return (2 ** (x + 0.5)) + 1;
}
noInline(powOfTwoNumericDoubleExp);

function powOfTwoConstOutsideInt32(flag) {
    if (flag === 0)
        return 2 ** 32;
    if (flag === 1)
        return Math.pow(2, 53);
    return Math.pow(2, -52);
}
noInline(powOfTwoConstOutsideInt32);

function powOfTwoMixedUndefined(x) {
    return 2 ** x;
}
noInline(powOfTwoMixedUndefined);

function powOfTwoBoolean(flag) {
    return 2 ** flag;
}
noInline(powOfTwoBoolean);

function powBaseThreePlusOne(exp) {
    return (3 ** exp) + 1;
}
noInline(powBaseThreePlusOne);

function mathPowBaseThreePlusOne(exp) {
    return Math.pow(3, exp) + 1;
}
noInline(mathPowBaseThreePlusOne);

function powGeneralOverflow(base, exp) {
    return base ** exp;
}
noInline(powGeneralOverflow);

function mathPowGeneralOverflow(base, exp) {
    return Math.pow(base, exp);
}
noInline(mathPowGeneralOverflow);

function powTruncatedOverflow(x) {
    return (2 ** x) | 0;
}
noInline(powTruncatedOverflow);

function powTruncatedTransition(x) {
    return (2 ** x) | 0;
}
noInline(powTruncatedTransition);

function powSqrtInt32(x) {
    return (x ** 0.5) + 1;
}
noInline(powSqrtInt32);

function mathPowSqrtInt32(x) {
    return Math.pow(x, 0.5) + 1;
}
noInline(mathPowSqrtInt32);

function powNegZero(x) {
    return x ** 3;
}
noInline(powNegZero);

function powBigInt(a, b) {
    return a ** b;
}
noInline(powBigInt);

function inlinedPowHelper(base, exp) {
    return base ** exp;
}

function inlinedPowCaller(base, exp) {
    return inlinedPowHelper(base, exp) + 1;
}
noInline(inlinedPowCaller);

function inlinedMathPowHelper(base, exp) {
    return Math.pow(base, exp);
}

function inlinedMathPowCaller(base, exp) {
    return inlinedMathPowHelper(base, exp) + 1;
}
noInline(inlinedMathPowCaller);

var globalStoredFloatPow = 0.5;
const floatStoreClosure = (() => {
    let closureStoredFloatPow = 0.5;
    function store(obj, base, exp) {
        obj.pow = base ** exp;
        closureStoredFloatPow = Math.pow(base, exp);
        globalStoredFloatPow = base ** exp;
    }
    noInline(store);
    return { store, get: () => closureStoredFloatPow };
})();

const floatStoreTarget = { pow: 0.5 };

var globalStoredPow = 0;
const storeClosure = (() => {
    let closureStoredPow = 0;
    function store(obj, base, exp) {
        obj.pow = base ** exp;
        closureStoredPow = Math.pow(base, exp);
        globalStoredPow = base ** exp;
    }
    noInline(store);
    return { store, get: () => closureStoredPow };
})();

const storeTarget = { pow: 0 };
const expectedStores = [1, 3, 9, 27];

for (let i = 0; i < testLoopCount; ++i) {
    shouldBeInt32(powOfTwoMinusOne(i & 15), (1 << ((i & 15) + 1)) - 1);
    shouldBeInt32(powOfTwoMinusOne(29), 1073741823);

    shouldBeInt32(powInt(3, 4), 81);
    shouldBeInt32(powInt(-2, 31), -2147483648);
    shouldNotBeInt32(powInt(-0, 1), -0);
    shouldBeInt32(powInt(-0, 2), 0);
    shouldNotBeInt32(powInt(1.5, 2), 2.25);
    shouldNotBeInt32(powInt(2, 31), 2147483648);
    shouldBeInt32(powInt(4, 0.5), 2);

    if (i < 64 || (i & 63) === 0) {
        shouldBeInt32(powOfTwoMinusOne(0), 1);
        shouldBeInt32(powOfTwoMinusOne(1), 3);
        shouldBeInt32(powOfTwoMinusOne(3), 15);
        shouldBeInt32(powOfTwoMinusOne(12), 8191);
        shouldBeInt32(powInt(-3, 3), -27);
        shouldBeInt32(powInt(2147483647, 1), 2147483647);
        shouldNotBeInt32(powInt(-2147483649, 1), -2147483649);
        shouldBeInt32(powInt(0, 0), 1);
        shouldBeInt32(powInt(5, 0), 1);
        shouldBeInt32(powInt(0, 3), 0);
        shouldNotBeInt32(powInt(-0, 3), -0);
        shouldBeInt32(powInt(-0, 0), 1);
        shouldNotBeInt32(powInt(2, -1), 0.5);
        shouldNotBeInt32(powInt(NaN, 1), NaN);
        shouldBeInt32(powInt(NaN, 0), 1);
        shouldNotBeInt32(powInt(Infinity, 1), Infinity);
        shouldNotBeInt32(powInt(-Infinity, 1), -Infinity);
        shouldNotBeInt32(powInt(1e200, 2), Infinity);
        shouldNotBeInt32(powInt(-1e-200, 3), -0);
        shouldNotBeInt32(powInt(2, 64), 18446744073709551616);
        shouldBeInt32(powInt(2, -1075), 0);
    }

    shouldBeInt32(powOfTwoOverflow(i & 15), 1 << (i & 15));

    shouldNotBeInt32(powOfTwoDoubleExp(0.5), Math.SQRT2 + 1);
    shouldNotBeInt32(powOfTwoNumericDoubleExp(0), Math.SQRT2 + 1);
    let constCase = i % 3;
    shouldNotBeInt32(powOfTwoConstOutsideInt32(constCase), constCase === 0 ? 4294967296 : (constCase === 1 ? 9007199254740992 : 2 ** -52));

    if ((i & 7) === 0)
        shouldNotBeInt32(powOfTwoMixedUndefined(undefined), NaN);
    else
        shouldBeInt32(powOfTwoMixedUndefined(i & 7), 1 << (i & 7));

    shouldBeInt32(powOfTwoBoolean((i & 1) === 0), (i & 1) === 0 ? 2 : 1);

    let exp3 = i & 7;
    let expected3 = [1, 3, 9, 27, 81, 243, 729, 2187][exp3];
    shouldBeInt32(powBaseThreePlusOne(exp3), expected3 + 1);
    shouldBeInt32(mathPowBaseThreePlusOne(exp3), expected3 + 1);
    shouldBeInt32(powGeneralOverflow(3, exp3), expected3);
    shouldBeInt32(mathPowGeneralOverflow(3, exp3), expected3);

    shouldBeInt32(powTruncatedOverflow(32), 0);
    shouldBeInt32(powTruncatedTransition(i & 15), 1 << (i & 15));

    let sqIndex = i & 3;
    let square = [4, 9, 16, 25][sqIndex];
    shouldBeInt32(powSqrtInt32(square), sqIndex + 3);
    shouldBeInt32(mathPowSqrtInt32(square), sqIndex + 3);

    shouldNotBeInt32(powNegZero(-0), -0);
    shouldBe(powBigInt(2n, BigInt(i & 7)), 1n << BigInt(i & 7));

    shouldBeInt32(inlinedPowCaller(2, i & 15), (1 << (i & 15)) + 1);
    shouldBeInt32(inlinedMathPowCaller(2, i & 15), (1 << (i & 15)) + 1);

    floatStoreClosure.store(floatStoreTarget, (i & 1) ? 1.5 : 2.5, 2);
    let expectedFloatStore = (i & 1) ? 2.25 : 6.25;
    shouldNotBeInt32(floatStoreTarget.pow, expectedFloatStore);
    shouldNotBeInt32(floatStoreClosure.get(), expectedFloatStore);
    shouldNotBeInt32(globalStoredFloatPow, expectedFloatStore);

    storeClosure.store(storeTarget, 3, i & 3);
    let expectedStore = expectedStores[i & 3];
    shouldBeInt32(storeTarget.pow, expectedStore);
    shouldBeInt32(storeClosure.get(), expectedStore);
    shouldBeInt32(globalStoredPow, expectedStore);
}

for (let i = 0; i < testLoopCount; ++i) {
    shouldBeInt32(powOfTwoOverflow(i & 15), 1 << (i & 15));
    shouldBeInt32(powTruncatedTransition(32), 0);
    if (i < 64 || (i & 15) === 0) {
        shouldBeInt32(powOfTwoOverflow(30), 1073741824);
        shouldNotBeInt32(powOfTwoOverflow(31), 2147483648);
        shouldNotBeInt32(powOfTwoOverflow(40), 1099511627776);
        shouldNotBeInt32(powOfTwoOverflow(-1), 0.5);
        shouldNotBeInt32(powOfTwoOverflow(-2), 0.25);
        shouldNotBeInt32(powOfTwoOverflow(0.5), Math.SQRT2);
        shouldNotBeInt32(powOfTwoOverflow(NaN), NaN);

        shouldNotBeInt32(powGeneralOverflow(3, 25), 847288609443);
        shouldNotBeInt32(powGeneralOverflow(-0, 3), -0);
        shouldNotBeInt32(powGeneralOverflow(2, -1), 0.5);
        shouldNotBeInt32(mathPowGeneralOverflow(3, 25), 847288609443);
        shouldNotBeInt32(mathPowGeneralOverflow(-0, 3), -0);
        shouldNotBeInt32(mathPowGeneralOverflow(2, -1), 0.5);

        shouldNotBeInt32(inlinedPowCaller(2, 31), 2147483649);
        shouldNotBeInt32(inlinedPowCaller(2, -1), 1.5);
        shouldNotBeInt32(inlinedMathPowCaller(2, 31), 2147483649);
        shouldNotBeInt32(inlinedMathPowCaller(2, -1), 1.5);

        shouldNotBeInt32(powSqrtInt32(2), Math.SQRT2 + 1);
        shouldNotBeInt32(mathPowSqrtInt32(2), Math.SQRT2 + 1);
    }
}

shouldBe(powOfTwoMinusOne(30), 2147483647);
shouldNotBeInt32(powOfTwoMinusOne(31), 4294967295);
