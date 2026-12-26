function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(message + ": expected " + JSON.stringify(expected) + " but got " + JSON.stringify(actual));
}

function lower(string) {
    return string.toLowerCase();
}
noInline(lower);

function lowerRuntime(string) {
    return String.prototype.toLowerCase.call({ toString() { return string; } });
}
noInline(lowerRuntime);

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

let latin1 = "xxABCdef-ghi-jkl-MNO";
let latin1NonASCII = "xx\u00C0bc-def\u00E9";
let wide = "xx\u00C0bc-def\u3042GHI";
let wideASCIIUpper = "xx-defGHI\u3042";
let wideExpanding = "xxdef\u0130ghi";

shouldBe(is8BitString(latin1), true, "latin1 is 8-bit");
shouldBe(is8BitString(latin1NonASCII), true, "latin1NonASCII is 8-bit");
shouldBe(is8BitString(wide), false, "wide is 16-bit");
shouldBe(is8BitString(wideASCIIUpper), false, "wideASCIIUpper is 16-bit");
shouldBe(is8BitString(wideExpanding), false, "wideExpanding is 16-bit");

let fallbackCases = [
    [latin1, 2, 9, "abcdef-", "uppercase 8-bit substring"],
    [latin1, 16, 20, "-mno", "uppercase at the end"],
    [latin1, 5, 19, "def-ghi-jkl-mn", "uppercase after lowercase prefix in 8-bit substring"],
    [latin1NonASCII, 1, 6, "x\u00E0bc-", "Latin-1 uppercase in 8-bit substring"],
    [latin1NonASCII, 5, 10, "-def\u00E9", "Latin-1 lowercase non-ASCII in 8-bit substring"],
    [wide, 4, 10, "c-def\u3042", "lowercase 16-bit substring with non-ASCII"],
    [wide, 1, 5, "x\u00E0bc", "Latin-1 uppercase in 16-bit substring"],
    [wide, 9, 13, "\u3042ghi", "uppercase after non-ASCII"],
    [wide, 10, 13, "ghi", "ASCII uppercase in 16-bit substring"],
    [wideASCIIUpper, 2, 9, "-defghi", "ASCII uppercase after lowercase prefix in 16-bit substring"],
    [wideExpanding, 2, 9, "defi\u0307ghi", "expanding non-ASCII after lowercase prefix in 16-bit substring"],
    [latin1, 3, 3, "", "empty substring"],
];

let ropeLeft = "abc-def-";
let ropeRightLower = "ghi-jkl";
let ropeRightUpper = "GHI-JKL";

for (let i = 0; i < testLoopCount; ++i) {
    shouldStayUnresolvedRope(lower, latin1.substring(5, 13 + (i % 3)), "def-ghi-jkl".substring(0, 8 + (i % 3)), "lowercase 8-bit substring");
    shouldStayUnresolvedRope(lower, ropeSubstring(wide, 5, 9), "-def", "lowercase ASCII 16-bit substring");
    shouldStayUnresolvedRope(lowerRuntime, latin1.substring(5, 13 + (i % 3)), "def-ghi-jkl".substring(0, 8 + (i % 3)), "lowercase 8-bit substring (runtime)");
    shouldStayUnresolvedRope(lowerRuntime, ropeSubstring(wide, 5, 9), "-def", "lowercase ASCII 16-bit substring (runtime)");
    shouldBe(lower(ropeLeft + ropeRightLower), "abc-def-ghi-jkl", "already lowercase concat rope");
    shouldBe(lower(ropeLeft + ropeRightUpper), "abc-def-ghi-jkl", "mixed case concat rope");
    let entry = fallbackCases[i % fallbackCases.length];
    shouldBe(lower(ropeSubstring(entry[0], entry[1], entry[2])), entry[3], entry[4]);
    shouldBe(lowerRuntime(ropeSubstring(entry[0], entry[1], entry[2])), entry[3], entry[4] + " (runtime)");
}
