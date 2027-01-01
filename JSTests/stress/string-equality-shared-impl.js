function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + ", expected: " + expected);
}

function nonAtom(string) {
    return string.split("").join("");
}

function atom(string) {
    let result = nonAtom(string);
    ({ })[result] = true;
    return result;
}

function resolvedSubstring(base, start, end) {
    let result = base.substring(start, end);
    new Set([result]);
    return result;
}

const latin1 = "abcdefghijklmnopqrstuvwxyz";
const utf16 = "abcdefghijklmnopqrstuvwxy\u3042";

function stringToString(a, b) { return a === b; }
function stringToStringLoose(a, b) { return a == b; }
function stringToUntyped(a, b) { return a === b; }
function untypedToUntyped(a, b) { return a === b; }
function constantOnLeft(a) { return "abcdefghijklmnopqrstuvwxy\u3042" === a; }
function constantOnRight(a) { return a === "abcdefghijklmnopqrstuvwxyz"; }
noInline(stringToString);
noInline(stringToStringLoose);
noInline(stringToUntyped);
noInline(untypedToUntyped);
noInline(constantOnLeft);
noInline(constantOnRight);

const contents = [latin1, utf16, "_" + latin1.slice(1), latin1 + "_", "abcdefgh", "abcdefg"];
const strings = contents.flatMap((content, index) => [atom(content), atom(content), nonAtom(content)].map(value => ({ value, index })));
const values = [...strings, { value: 42, index: -1 }, { value: { }, index: -2 }, { value: null, index: -3 }];

const base = nonAtom(latin1.repeat(4));
const prefix = resolvedSubstring(base, 0, 100);
const samePrefix = resolvedSubstring(base, 0, 100);
const shifted = resolvedSubstring(base, 1, 101);

for (let i = 0; i < testLoopCount; ++i) {
    let a = strings[i % strings.length];
    let b = strings[Math.floor(i / strings.length) % strings.length];
    shouldBe(stringToString(a.value, b.value), a.index === b.index);
    shouldBe(stringToStringLoose(a.value, b.value), a.index === b.index);
    shouldBe(constantOnLeft(a.value), a.index === 1);
    shouldBe(constantOnRight(a.value), a.index === 0);

    let c = values[i % values.length];
    let d = values[Math.floor(i / values.length) % values.length];
    shouldBe(stringToUntyped(b.value, c.value), b.index === c.index);
    shouldBe(untypedToUntyped(c.value, d.value), c.index === d.index);
    shouldBe(untypedToUntyped(d.value, c.value), c.index === d.index);

    shouldBe(stringToString(prefix, samePrefix), true);
    shouldBe(stringToString(prefix, base), false);
    shouldBe(stringToString(prefix, shifted), false);
}
