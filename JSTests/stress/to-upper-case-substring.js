function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(message + ": expected " + JSON.stringify(expected) + " but got " + JSON.stringify(actual));
}

function upper(string) {
    return string.toUpperCase();
}
noInline(upper);

function upperRuntime(string) {
    return String.prototype.toUpperCase.call({ toString() { return string; } });
}
noInline(upperRuntime);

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

let latin1 = "XXabcDEF-GHI-JKL-mno";
let latin1NonASCII = "XX\u00E0BC-DEF\u00C9";
let latin1Special = "XXDEF-\u00DF-\u00FF";
let wide = "XX\u00E0BC-DEF\u3042ghi";
let wideASCIILower = "XX-DEFghi\u3042";
let wideSharpS = "XXDEF-\u00DF\u3042";

shouldBe(is8BitString(latin1), true, "latin1 is 8-bit");
shouldBe(is8BitString(latin1NonASCII), true, "latin1NonASCII is 8-bit");
shouldBe(is8BitString(latin1Special), true, "latin1Special is 8-bit");
shouldBe(is8BitString(wide), false, "wide is 16-bit");
shouldBe(is8BitString(wideASCIILower), false, "wideASCIILower is 16-bit");
shouldBe(is8BitString(wideSharpS), false, "wideSharpS is 16-bit");

let fallbackCases = [
    [latin1, 2, 9, "ABCDEF-", "lowercase 8-bit substring"],
    [latin1, 16, 20, "-MNO", "lowercase at the end"],
    [latin1, 5, 19, "DEF-GHI-JKL-MN", "lowercase after uppercase prefix in 8-bit substring"],
    [latin1NonASCII, 1, 6, "X\u00C0BC-", "Latin-1 lowercase in 8-bit substring"],
    [latin1NonASCII, 5, 10, "-DEF\u00C9", "Latin-1 uppercase non-ASCII in 8-bit substring"],
    [latin1Special, 2, 7, "DEF-SS", "sharp-s after uppercase prefix in 8-bit substring"],
    [latin1Special, 2, 9, "DEF-SS-\u0178", "sharp-s and upconverting Latin-1 in 8-bit substring"],
    [wide, 4, 10, "C-DEF\u3042", "uppercase 16-bit substring with non-ASCII"],
    [wide, 1, 5, "X\u00C0BC", "Latin-1 lowercase in 16-bit substring"],
    [wide, 9, 13, "\u3042GHI", "lowercase after non-ASCII"],
    [wide, 10, 13, "GHI", "ASCII lowercase in 16-bit substring"],
    [wideASCIILower, 2, 9, "-DEFGHI", "ASCII lowercase after uppercase prefix in 16-bit substring"],
    [wideSharpS, 2, 8, "DEF-SS\u3042", "sharp-s after uppercase prefix in 16-bit substring"],
    [latin1, 3, 3, "", "empty substring"],
];

let ropeLeft = "ABC-DEF-";
let ropeRightUpper = "GHI-JKL";
let ropeRightLower = "ghi-jkl";

for (let i = 0; i < testLoopCount; ++i) {
    shouldStayUnresolvedRope(upper, latin1.substring(5, 13 + (i % 3)), "DEF-GHI-JKL".substring(0, 8 + (i % 3)), "uppercase 8-bit substring");
    shouldStayUnresolvedRope(upper, ropeSubstring(wide, 5, 9), "-DEF", "uppercase ASCII 16-bit substring");
    shouldStayUnresolvedRope(upperRuntime, latin1.substring(5, 13 + (i % 3)), "DEF-GHI-JKL".substring(0, 8 + (i % 3)), "uppercase 8-bit substring (runtime)");
    shouldStayUnresolvedRope(upperRuntime, ropeSubstring(wide, 5, 9), "-DEF", "uppercase ASCII 16-bit substring (runtime)");
    shouldBe(upper(ropeLeft + ropeRightUpper), "ABC-DEF-GHI-JKL", "already uppercase concat rope");
    shouldBe(upper(ropeLeft + ropeRightLower), "ABC-DEF-GHI-JKL", "mixed case concat rope");
    let entry = fallbackCases[i % fallbackCases.length];
    shouldBe(upper(ropeSubstring(entry[0], entry[1], entry[2])), entry[3], entry[4]);
    shouldBe(upperRuntime(ropeSubstring(entry[0], entry[1], entry[2])), entry[3], entry[4] + " (runtime)");
}
