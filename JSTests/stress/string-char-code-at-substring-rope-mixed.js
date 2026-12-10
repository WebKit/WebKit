function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error("bad value " + message + ": " + actual + " expected: " + expected);
}

function charCodeAt(string, index) {
    return string.charCodeAt(index);
}
noInline(charCodeAt);

function codePointAt(string, index) {
    return string.codePointAt(index);
}
noInline(codePointAt);

function charCodeAtAndGetByVal(string, index) {
    return string.charCodeAt(index) * 0x10000 + string[index].charCodeAt(0);
}
noInline(charCodeAtAndGetByVal);

function sumCharCodes(string) {
    let result = 0;
    for (let i = 0; i < string.length; ++i)
        result = (result * 31 + string.charCodeAt(i)) | 0;
    return result;
}
noInline(sumCharCodes);

function sumCodePoints(string) {
    let result = 0;
    for (let i = 0; i < string.length; ++i)
        result = (result * 31 + string.codePointAt(i)) | 0;
    return result;
}
noInline(sumCodePoints);

function hash(values) {
    let result = 0;
    for (let value of values)
        result = (result * 31 + value) | 0;
    return result;
}

function codePointsOf(units) {
    let result = [];
    for (let i = 0; i < units.length; ++i) {
        let lead = units[i];
        if (lead >= 0xd800 && lead <= 0xdbff && i + 1 < units.length) {
            let trail = units[i + 1];
            if (trail >= 0xdc00 && trail <= 0xdfff) {
                result.push((lead - 0xd800) * 0x400 + (trail - 0xdc00) + 0x10000);
                continue;
            }
        }
        result.push(lead);
    }
    return result;
}

function unitsOf(string) {
    let result = [];
    for (let i = 0; i < string.length; ++i)
        result.push(String.prototype.charCodeAt.call(string, i));
    return result;
}

function expectation(units) {
    let codePoints = codePointsOf(units);
    return { units, codePoints, unitsHash: hash(units), codePointsHash: hash(codePoints) };
}

function check(string, expected, message) {
    let { units, codePoints } = expected;
    for (let i = 0; i < units.length; ++i) {
        shouldBe(charCodeAt(string, i), units[i], `charCodeAt ${message} ${i}`);
        shouldBe(codePointAt(string, i), codePoints[i], `codePointAt ${message} ${i}`);
    }
    shouldBe(sumCharCodes(string), expected.unitsHash, `sumCharCodes ${message}`);
    shouldBe(sumCodePoints(string), expected.codePointsHash, `sumCodePoints ${message}`);
    shouldBe(Number.isNaN(charCodeAt(string, units.length)), true, `charCodeAt out of bounds ${message}`);
    shouldBe(codePointAt(string, units.length), undefined, `codePointAt out of bounds ${message}`);
}

function checkWithGetByVal(string, expected, message) {
    let { units } = expected;
    for (let i = 0; i < units.length; ++i)
        shouldBe(charCodeAtAndGetByVal(string, i), units[i] * 0x10001, `charCodeAtAndGetByVal ${message} ${i}`);
    check(string, expected, message + " after GetByVal");
}

const ascii = "abcdefghijklmnopqrstuvwxyz";
const atom = "bcdefghijklmnopqrstuvwxyz";
const surrogates = "x\ud83c\udca1y\ud83c\udcb2z\ud83c".repeat(3);
const asciiUnits = unitsOf(ascii);
const surrogateUnits = unitsOf(surrogates);
const object = { };

const cases = [
    {
        message: "16-bit base",
        expected: expectation(asciiUnits.slice(2, 20)),
        run(expected, message) {
            check($vm.make16BitStringIfPossible(ascii).slice(2, 20), expected, message);
        },
    },
    {
        message: "base atomized to 8-bit",
        expected: expectation(asciiUnits.slice(4, 18)),
        run(expected, message) {
            let base = $vm.make16BitStringIfPossible(atom);
            check(base.slice(3, 17), expected, message + " before atomizing");
            let substring = base.slice(3, 17);
            object[base] = 42;
            shouldBe(object[atom], 42, message);
            check(substring, expected, message);
        },
    },
    {
        message: "surrogates",
        expected: expectation(surrogateUnits.slice(1, 15)),
        run(expected, message) { check(surrogates.slice(1, 15), expected, message); },
    },
    {
        message: "split surrogate",
        expected: expectation(surrogateUnits.slice(2, 16)),
        run(expected, message) { check(surrogates.slice(2, 16), expected, message); },
    },
    {
        message: "concatenation",
        expected: expectation(asciiUnits.slice(0, 5).concat(asciiUnits.slice(7))),
        run(expected, message) { check(ascii.slice(0, 5) + ascii.slice(7), expected, message); },
    },
    {
        message: "nested rope",
        expected: expectation(asciiUnits.slice(3, 9).concat(surrogateUnits.slice(4))),
        run(expected, message) { check(ascii.slice(3, 9) + (surrogates.slice(4, 10) + surrogates.slice(10)), expected, message); },
    },
    {
        message: "substring of substring",
        expected: expectation(asciiUnits.slice(3, 13)),
        run(expected, message) { check(ascii.slice(1).slice(2, 12), expected, message); },
    },
    {
        message: "two characters",
        expected: expectation(asciiUnits.slice(5, 7)),
        run(expected, message) { check(ascii.slice(5, 7), expected, message); },
    },
    {
        message: "resolved",
        expected: expectation(asciiUnits),
        run(expected, message) { check(ascii, expected, message); },
    },
    {
        message: "GetByVal on substring",
        expected: expectation(surrogateUnits.slice(1, 15)),
        run(expected, message) { checkWithGetByVal(surrogates.slice(1, 15), expected, message); },
    },
    {
        message: "GetByVal on concatenation",
        expected: expectation(asciiUnits.slice(0, 5).concat(asciiUnits.slice(7))),
        run(expected, message) { checkWithGetByVal(ascii.slice(0, 5) + ascii.slice(7), expected, message); },
    },
];

for (let iteration = 0; iteration < testLoopCount; ++iteration) {
    let testCase = cases[iteration % cases.length];
    testCase.run(testCase.expected, testCase.message);
}
