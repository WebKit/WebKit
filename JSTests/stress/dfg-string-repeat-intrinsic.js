function assert(condition, message) {
    if (!condition)
        throw new Error(message || "assertion failed");
}

function repeatSpace(n) {
    return " ".repeat(n);
}
noInline(repeatSpace);

function repeatTab(n) {
    return "\t".repeat(n);
}
noInline(repeatTab);

function repeatHighLatin1(n) {
    return "\u00e9".repeat(n);
}
noInline(repeatHighLatin1);

function repeat16Bit(n) {
    return "\u03b1".repeat(n);
}
noInline(repeat16Bit);

function repeatMulti(n) {
    return "ab".repeat(n);
}
noInline(repeatMulti);

function repeatDynamic(s, n) {
    return s.repeat(n);
}
noInline(repeatDynamic);

function repeatNoArg(s) {
    return s.repeat();
}
noInline(repeatNoArg);

function repeatConst0(s) {
    return s.repeat(0);
}
noInline(repeatConst0);

function repeatConst1(s) {
    return s.repeat(1);
}
noInline(repeatConst1);

function repeatLit0() {
    return " ".repeat(0);
}
noInline(repeatLit0);

function repeatLit1() {
    return " ".repeat(1);
}
noInline(repeatLit1);

function repeatCall(s, n) {
    return String.prototype.repeat.call(s, n);
}
noInline(repeatCall);

function repeatCallNoArg(s) {
    return String.prototype.repeat.call(s);
}
noInline(repeatCallNoArg);

function repeatCallConst0(s) {
    return String.prototype.repeat.call(s, 0);
}
noInline(repeatCallConst0);

function repeatCallConst1(s) {
    return String.prototype.repeat.call(s, 1);
}
noInline(repeatCallConst1);

function repeatPolymorphicCount(n) {
    return " ".repeat(n);
}
noInline(repeatPolymorphicCount);

const iterations = Math.min(testLoopCount, 20000);
for (let i = 0; i < iterations; ++i) {
    assert(repeatSpace(0) === "");
    assert(repeatSpace(1) === " ");
    assert(repeatSpace(2) === "  ");
    assert(repeatSpace(3) === "   ");
    assert(repeatSpace(4) === "    ");
    assert(repeatSpace(7) === "       ");

    assert(repeatTab(0) === "");
    assert(repeatTab(1) === "\t");
    assert(repeatTab(2) === "\t\t");
    assert(repeatTab(4) === "\t\t\t\t");

    assert(repeatHighLatin1(0) === "");
    assert(repeatHighLatin1(1) === "\u00e9");
    assert(repeatHighLatin1(2) === "\u00e9\u00e9");
    assert(repeatHighLatin1(4) === "\u00e9\u00e9\u00e9\u00e9");

    assert(repeat16Bit(0) === "");
    assert(repeat16Bit(1) === "\u03b1");
    assert(repeat16Bit(2) === "\u03b1\u03b1");
    assert(repeat16Bit(4) === "\u03b1\u03b1\u03b1\u03b1");

    assert(repeatMulti(0) === "");
    assert(repeatMulti(1) === "ab");
    assert(repeatMulti(2) === "abab");
    assert(repeatMulti(4) === "abababab");

    assert(repeatDynamic("ab", 0) === "");
    assert(repeatDynamic("ab", 1) === "ab");
    assert(repeatDynamic("ab", 2) === "abab");
    assert(repeatDynamic("ab", 3) === "ababab");
    assert(repeatDynamic("", 5) === "");
    assert(repeatDynamic("\u03b1", 2) === "\u03b1\u03b1");

    assert(repeatNoArg("hello") === "");
    assert(repeatConst0("hello") === "");
    assert(repeatConst1("hello") === "hello");
    assert(repeatLit0() === "");
    assert(repeatLit1() === " ");
    assert(repeatCall("ab", 2) === "abab");
    assert(repeatCallNoArg("hello") === "");
    assert(repeatCallConst0("hello") === "");
    assert(repeatCallConst1("hello") === "hello");
    assert(repeatPolymorphicCount(2) === "  ");
}

function checkThrows(fn, ErrorCtor) {
    let threw = false;
    try {
        fn();
    } catch (e) {
        threw = e instanceof ErrorCtor;
    }
    assert(threw, "expected " + ErrorCtor.name);
}

checkThrows(() => repeatSpace(-1), RangeError);
checkThrows(() => repeatTab(-5), RangeError);
checkThrows(() => repeatDynamic("", -1), RangeError);
checkThrows(() => repeatDynamic("abc", -2), RangeError);
checkThrows(() => repeatSpace(Infinity), RangeError);
checkThrows(() => repeatSpace(-Infinity), RangeError);

assert(repeatSpace(2.9) === "  ");
assert(repeatSpace(NaN) === "");
assert(repeatSpace(-0) === "");
assert(repeatSpace("3") === "   ");
assert(String.prototype.repeat.call({ toString() { return "z"; } }, 3) === "zzz");
checkThrows(() => String.prototype.repeat.call(null, 2), TypeError);

let toStringCalls = 0;
const customReceiver = {
    toString() {
        ++toStringCalls;
        return "z";
    }
};

checkThrows(() => repeatCall(null, 2), TypeError);
checkThrows(() => repeatCall(undefined, 2), TypeError);
assert(repeatCall(customReceiver, 3) === "zzz");
assert(toStringCalls === 1);
assert(repeatCall(new String("z"), 2) === "zz");
assert(repeatCall(42, 2) === "4242");

checkThrows(() => repeatCallNoArg(null), TypeError);
checkThrows(() => repeatCallNoArg(undefined), TypeError);
assert(repeatCallNoArg(customReceiver) === "");
assert(toStringCalls === 2);
assert(repeatCallNoArg(new String("z")) === "");
assert(repeatCallNoArg(42) === "");

checkThrows(() => repeatCallConst0(null), TypeError);
checkThrows(() => repeatCallConst0(undefined), TypeError);
assert(repeatCallConst0(customReceiver) === "");
assert(toStringCalls === 3);
assert(repeatCallConst0(new String("z")) === "");
assert(repeatCallConst0(42) === "");

checkThrows(() => repeatCallConst1(null), TypeError);
checkThrows(() => repeatCallConst1(undefined), TypeError);
assert(repeatCallConst1(customReceiver) === "z");
assert(toStringCalls === 4);
assert(repeatCallConst1(new String("z")) === "z");
assert(repeatCallConst1(42) === "42");

const polymorphicIterations = Math.min(testLoopCount, 1000);
for (let i = 0; i < polymorphicIterations; ++i) {
    assert(repeatCall(42, 2) === "4242");
    assert(repeatCall("a", 2) === "aa");
    assert(repeatCallNoArg(42) === "");
    assert(repeatCallNoArg("a") === "");
    assert(repeatPolymorphicCount(2.9) === "  ");
    assert(repeatPolymorphicCount(2) === "  ");
}

const origRepeat = String.prototype.repeat;
String.prototype.repeat = function(n) { return "overridden:" + this + ":" + n; };
assert(repeatSpace(2) === "overridden: :2");
String.prototype.repeat = origRepeat;
assert(repeatSpace(2) === "  ");
