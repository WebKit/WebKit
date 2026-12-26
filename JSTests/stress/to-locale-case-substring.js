function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(message + ": expected " + JSON.stringify(expected) + " but got " + JSON.stringify(actual));
}

function ropeSubstring(string, start, end) {
    return string.substring(start, end);
}
noInline(ropeSubstring);

function shouldStayUnresolvedRope(fn, sub, expected, message) {
    if (!isRope(sub))
        throw new Error(message + ": input was not a rope");
    let result = fn(sub);
    if (!isRope(result))
        throw new Error(message + ": result did not stay a rope");
    if (!isRope(sub))
        throw new Error(message + ": input did not stay a rope");
    shouldBe(result, expected, message);
}

let lowerLatin1 = "xxABCdef-ghi-jkl-MNO";
let lowerWide = "xx\u00C0bc-def\u3042GHI";
let upperLatin1 = "XXabcDEF-GHI-JKL-mno";
let upperWide = "XX\u00E0BC-DEF\u3042ghi";
let turkishLower = "xxdef-I-ghi";
let turkishUpper = "XXDEF-i-GHI";

shouldBe(is8BitString(lowerLatin1), true, "lowerLatin1 is 8-bit");
shouldBe(is8BitString(lowerWide), false, "lowerWide is 16-bit");
shouldBe(is8BitString(upperLatin1), true, "upperLatin1 is 8-bit");
shouldBe(is8BitString(upperWide), false, "upperWide is 16-bit");

let iterations = Math.min(testLoopCount, 1000);
for (let i = 0; i < iterations; ++i) {
    shouldStayUnresolvedRope(s => s.toLocaleLowerCase(), lowerLatin1.substring(5, 13 + (i % 3)), "def-ghi-jkl".substring(0, 8 + (i % 3)), "toLocaleLowerCase default 8-bit");
    shouldStayUnresolvedRope(s => s.toLocaleLowerCase("en"), lowerLatin1.substring(5, 13 + (i % 3)), "def-ghi-jkl".substring(0, 8 + (i % 3)), "toLocaleLowerCase en 8-bit");
    shouldStayUnresolvedRope(s => s.toLocaleLowerCase("tr"), lowerLatin1.substring(5, 13 + (i % 3)), "def-ghi-jkl".substring(0, 8 + (i % 3)), "toLocaleLowerCase tr 8-bit");
    shouldStayUnresolvedRope(s => s.toLocaleLowerCase(), ropeSubstring(lowerWide, 5, 9), "-def", "toLocaleLowerCase default 16-bit");
    shouldStayUnresolvedRope(s => s.toLocaleLowerCase("en"), ropeSubstring(lowerWide, 5, 9), "-def", "toLocaleLowerCase en 16-bit");
    shouldStayUnresolvedRope(s => s.toLocaleLowerCase("tr"), ropeSubstring(lowerWide, 5, 9), "-def", "toLocaleLowerCase tr 16-bit");

    shouldStayUnresolvedRope(s => s.toLocaleUpperCase(), upperLatin1.substring(5, 13 + (i % 3)), "DEF-GHI-JKL".substring(0, 8 + (i % 3)), "toLocaleUpperCase default 8-bit");
    shouldStayUnresolvedRope(s => s.toLocaleUpperCase("en"), upperLatin1.substring(5, 13 + (i % 3)), "DEF-GHI-JKL".substring(0, 8 + (i % 3)), "toLocaleUpperCase en 8-bit");
    shouldStayUnresolvedRope(s => s.toLocaleUpperCase("tr"), upperLatin1.substring(5, 13 + (i % 3)), "DEF-GHI-JKL".substring(0, 8 + (i % 3)), "toLocaleUpperCase tr 8-bit");
    shouldStayUnresolvedRope(s => s.toLocaleUpperCase(), ropeSubstring(upperWide, 5, 9), "-DEF", "toLocaleUpperCase default 16-bit");
    shouldStayUnresolvedRope(s => s.toLocaleUpperCase("en"), ropeSubstring(upperWide, 5, 9), "-DEF", "toLocaleUpperCase en 16-bit");
    shouldStayUnresolvedRope(s => s.toLocaleUpperCase("tr"), ropeSubstring(upperWide, 5, 9), "-DEF", "toLocaleUpperCase tr 16-bit");

    shouldBe(ropeSubstring(lowerLatin1, 5, 19).toLocaleLowerCase("en"), "def-ghi-jkl-mn", "toLocaleLowerCase en fallback");
    shouldBe(ropeSubstring(upperLatin1, 5, 19).toLocaleUpperCase("en"), "DEF-GHI-JKL-MN", "toLocaleUpperCase en fallback");

    let trLowerSub = ropeSubstring(turkishLower, 2, 11);
    shouldBe(trLowerSub.toLocaleLowerCase("tr"), "def-\u0131-ghi", "toLocaleLowerCase tr dotted I");
    shouldBe(isRope(trLowerSub), true, "toLocaleLowerCase tr keeps input substring rope unresolved");

    let trUpperSub = ropeSubstring(turkishUpper, 2, 11);
    shouldBe(trUpperSub.toLocaleUpperCase("tr"), "DEF-\u0130-GHI", "toLocaleUpperCase tr dotless i");
    shouldBe(isRope(trUpperSub), true, "toLocaleUpperCase tr keeps input substring rope unresolved");

    shouldBe(ropeSubstring(lowerLatin1, 3, 3).toLocaleLowerCase("tr"), "", "toLocaleLowerCase tr empty");
    shouldBe(ropeSubstring(upperLatin1, 3, 3).toLocaleUpperCase("tr"), "", "toLocaleUpperCase tr empty");
}

for (let locale of ["az", "el", "lt", "tr"]) {
    for (let code = 0; code < 128; ++code) {
        let ch = String.fromCharCode(code);
        let lowerSub = ropeSubstring("XX" + ch + ch + ch + "XX", 2, 5);
        if (code < 0x41 || code > 0x5A)
            shouldStayUnresolvedRope(s => s.toLocaleLowerCase(locale), lowerSub, ch + ch + ch, "ASCII lower " + locale + " " + code);
        let upperSub = ropeSubstring("xx" + ch + ch + ch + "xx", 2, 5);
        if (code < 0x61 || code > 0x7A)
            shouldStayUnresolvedRope(s => s.toLocaleUpperCase(locale), upperSub, ch + ch + ch, "ASCII upper " + locale + " " + code);
    }
}

let threw = false;
try {
    ropeSubstring(lowerLatin1, 5, 13).toLocaleLowerCase("not_a_valid_locale");
} catch (e) {
    threw = e instanceof RangeError;
}
shouldBe(threw, true, "invalid locale throws RangeError");
