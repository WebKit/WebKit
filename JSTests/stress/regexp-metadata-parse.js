function shouldBe(actual, expected, msg) {
    if (actual !== expected)
        throw new Error((msg ? msg + ": " : "") + "bad value: " + actual + " expected: " + expected);
}

function shouldThrowSyntaxError(fn) {
    let threw = false;
    try {
        fn();
    } catch (e) {
        if (e instanceof SyntaxError)
            threw = true;
        else
            throw new Error("unexpected error: " + e);
    }
    if (!threw)
        throw new Error("expected SyntaxError");
}

function checkExecCases(cases) {
    for (const [pattern, flags, input, expected] of cases) {
        const re = new RegExp(pattern, flags);
        const match = re.exec(input);
        shouldBe(match ? match[0] : null, expected, pattern + "/" + flags);
    }
}

shouldBe("xxabcyy".replace(/abc/g, "Z"), "xxZyy");
shouldBe("xxabcyy".replace(/a{1}b{1}c{1}/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/a{0}b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/(?:a){0}b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/(?:^a){0}b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/(?=a){0}b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/(?=a)?b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/(?!a)*b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/(?=a){0,2}b/g, "Z"), "xxZyy");
shouldBe("xxbyy".replace(/\1{0}b/g, "Z"), "xxZyy");
shouldBe("xx\u00e9yy".replace(/\u00e9/g, "E"), "xxEyy");
shouldBe("xx\u3042yy".replace(/\u3042/g, "A"), "xxAyy");
shouldBe("xx\u3042yy".replace(new RegExp("\u3042", "g"), "A"), "xxAyy");
shouldBe("xx\u{1F600}yy".replace(/\u{1F600}/gu, "S"), "xxSyy");
shouldBe("xxABCyy".replace(/abc/gi, "Z"), "xxZyy");
shouldBe("xxabcyy".replace(/abc/gy, "Z"), "xxabcyy");
shouldBe("xxabcyy".replace(/(?:abc)/g, "Z"), "xxZyy");
shouldBe("a\nb".replace(/\n/g, ","), "a,b");
shouldBe("a\r\nb".replace(/\r\n/g, ","), "a,b");

shouldBe("   hello   ".replace(/^\s+|\s+$/g, ""), "hello");
shouldBe("   hello   ".replace(/^\s*|\s*$/g, ""), "hello");
shouldBe("   hello".replace(/^\s+/, ""), "hello");
shouldBe("   hello".replace(/^\s*/, ""), "hello");
shouldBe("hello   ".replace(/\s+$/, ""), "hello");
shouldBe("hello   ".replace(/\s*$/, ""), "hello");
shouldBe("a\r\nb\nc\rd".split(/\r\n?|\n/).join(","), "a,b,c,d");
shouldBe("a\r\nb\nc\rd".split(/\n|\r\n?/).join(","), "a,b,c,d");
shouldBe("a\r\nb\nc".split(/\r?\n/).join(","), "a,b,c");
shouldBe(/^\s*$/.test("   "), true);
shouldBe(/^\s*$/.test(" a "), false);
shouldBe("a   b".replace(/\s+/g, "-"), "a-b");
shouldBe("   hello".replace(/^\s+?/, ""), "  hello");
shouldBe(/^$/.test(""), true);
shouldBe(/^$/.test("a"), false);

checkExecCases([
    ["ab{0}", "i", "A", "A"],
    ["a|b{0}", "", "x", ""],
    ["(a)b{0}", "", "a", "a"],
    ["a+b{0}", "", "aaa", "aaa"],
    ["\\u{1F600}b{0}", "u", "\u{1F600}", "\u{1F600}"],
    ["ab{0}", "m", "a", "a"],
    ["ab{0}", "y", "a", "a"],
    ["^a{0}\\s+", "", "   hi", "   "],
    ["\\s+a{0}$", "", "hi   ", "   "],
    ["(?:){0}^\\s+", "", "  hi", "  "],
    ["^\\s+a{0}|\\s+b{0}$", "", "  hi  ", "  "],
    ["a{0}\\r\\n?|\\n", "", "a\r\nb", "\r\n"],
    ["\\r\\n?\\n{0}|\\n", "", "a\r\nb", "\r\n"],
    ["(?=a){0}\\s+$", "", "hi  ", "  "],
    ["(?=a)?\\s+$", "", "hi  ", "  "],
    ["(?!a)*\\s+$", "", "hi  ", "  "],
    ["(?!a){0}b", "", "xb", "b"],
    ["(?i:a){0}b", "", "xb", "b"],
    ["\\u{1F600}{0}b", "u", "xb", "b"],
    ["(?=a)(b)?", "", "a", ""],
    ["(?=a)(a)?", "", "a", "a"],
]);

shouldBe("   hello".replace(new RegExp("^a{0}\\s+"), ""), "hello", "leading spaces replace");
shouldBe("hello   ".replace(new RegExp("\\s+a{0}$"), ""), "hello", "trailing spaces replace");
shouldBe("hello   ".replace(new RegExp("(?=a)?\\s+$"), ""), "hello", "zero-min assertion trailing spaces replace");
shouldBe("a\r\nb\nc\rd".split(new RegExp("a{0}\\r\\n?|\\n")).join(","), "a,b,c,d", "newlines split");

{
    const m = /(?<a>x)(y)(?<b>z)/.exec("xyz");
    shouldBe(m[1], "x");
    shouldBe(m[2], "y");
    shouldBe(m[3], "z");
    shouldBe(m.groups.a, "x");
    shouldBe(m.groups.b, "z");

    const dup = /(?:(?<x>foo)|(?<x>bar))-(\d+)/;
    const m1 = dup.exec("foo-12");
    shouldBe(m1.groups.x, "foo");
    shouldBe(m1[3], "12");
    const m2 = dup.exec("bar-34");
    shouldBe(m2.groups.x, "bar");
    shouldBe(m2[3], "34");

    const nestedZeroNamed = new RegExp("(?:(?<x>a){0})");
    const m3 = nestedZeroNamed.exec("a");
    shouldBe(m3[0], "");
    shouldBe(m3.length, 2);
    shouldBe(m3[1], undefined);
    shouldBe(typeof m3.groups, "object");
    shouldBe(Object.hasOwn(m3.groups, "x"), true);
    shouldBe(m3.groups.x, undefined);

    const reparse1 = new RegExp("\\2(a)");
    shouldBe(reparse1.exec("\x02a")[1], "a");
    const reparse2 = new RegExp("\\k<foo>(a)");
    shouldBe(reparse2.exec("k<foo>a")[1], "a");

    const reparseAtom1 = new RegExp("a\\2", "g");
    shouldBe("xa\x02y".replace(reparseAtom1, ""), "xy");
    shouldBe(reparseAtom1.exec("a\x02")[0], "a\x02");
    const reparseAtom2 = new RegExp("\\k<foo>", "g");
    shouldBe("xk<foo>y".replace(reparseAtom2, ""), "xy");
    shouldBe(reparseAtom2.exec("k<foo>")[0], "k<foo>");
    const reparseNamed = new RegExp("\\2(?<x>a)");
    const rm = reparseNamed.exec("\x02a");
    shouldBe(rm[0], "\x02a");
    shouldBe(rm[1], "a");
    shouldBe(rm.length, 2);
    shouldBe(rm.groups.x, "a");

    const leadUnicode = new RegExp("\\uD800", "gu");
    shouldBe("a\uD800\uDC00b".replace(leadUnicode, ""), "a\uD800\uDC00b");
    shouldBe("a\uD800b".replace(leadUnicode, ""), "ab");
    shouldBe(leadUnicode.exec("a\uD800\uDC00b"), null);
    shouldBe(leadUnicode.exec("a\uD800b")[0], "\uD800");

    const trailUnicode = new RegExp("\\uDC00", "gu");
    shouldBe("a\uD800\uDC00b".replace(trailUnicode, ""), "a\uD800\uDC00b");
    shouldBe("a\uDC00b".replace(trailUnicode, ""), "ab");
    shouldBe(trailUnicode.exec("a\uD800\uDC00b"), null);
    shouldBe(trailUnicode.exec("a\uDC00b")[0], "\uDC00");

    const leadLegacy = new RegExp("\\uD800", "g");
    shouldBe("a\uD800\uDC00b".replace(leadLegacy, ""), "a\uDC00b");
    shouldBe(leadLegacy.exec("a\uD800\uDC00b")[0], "\uD800");
}

{
    const bigQ = new RegExp("a{1500}");
    shouldBe(bigQ.test("a".repeat(1500)), true);
    shouldBe(bigQ.test("a".repeat(1499)), false);

    const deep = new RegExp("(".repeat(70) + "a" + ")".repeat(70));
    const dm = deep.exec("a");
    shouldBe(dm.length, 71);
    shouldBe(dm[70], "a");

    const vRe = new RegExp("[\\p{ASCII}--[0-9]]", "v");
    shouldBe(vRe.test("a"), true);
    shouldBe(vRe.test("5"), false);
    shouldThrowSyntaxError(() => new RegExp("[^\\q{ab|c}]", "v"));
}

shouldThrowSyntaxError(() => new RegExp("(a", ""));
shouldThrowSyntaxError(() => new RegExp("a{5,2}", ""));
shouldThrowSyntaxError(() => new RegExp("(?<a>x)(?<a>y)", ""));
shouldThrowSyntaxError(() => new RegExp("\\1", "u"));
shouldThrowSyntaxError(() => new RegExp("a{2147483647}a{2147483647}a{2}", ""));

{
    const fullNonAscii = /[\xA0-\uFFFF]/i;
    shouldBe(fullNonAscii.test("a"), false);
    shouldBe(fullNonAscii.test("A"), false);
    shouldBe(fullNonAscii.test("k"), false);
    shouldBe(fullNonAscii.test("s"), false);
    shouldBe(fullNonAscii.test("\x7F"), false);
    shouldBe(fullNonAscii.test("\x9F"), false);
    shouldBe(fullNonAscii.test("\xA0"), true);
    shouldBe(fullNonAscii.test("\xB5"), true);
    shouldBe(fullNonAscii.test("\u039C"), true);
    shouldBe(fullNonAscii.test("\u0178"), true);
    shouldBe(fullNonAscii.test("\uFFFF"), true);

    const belowB5 = Array.from({ length: 0xb5 }, (_, i) => String.fromCharCode(i)).join("");
    shouldBe(/[\xB5-\uFFFE\uFFFF]/i.test(belowB5), false);
    for (let c = 0x80; c < 0xb5; ++c)
        shouldBe(new RegExp("[\\x" + c.toString(16) + "]", "i").exec(belowB5)[0].charCodeAt(0), c);
    shouldBe(/[\xB6-\uFFFF]/i.test("\xB5"), true);

    const upperLatin = /[\xC0-\xD6]/i;
    shouldBe(upperLatin.test("\xE0"), true);
    shouldBe(upperLatin.test("\xF6"), true);
    shouldBe(upperLatin.test("\xD7"), false);

    const microOnly = /[\xA0-\xC0]/i;
    shouldBe(microOnly.test("\u039C"), true);
    shouldBe(microOnly.test("\u03BC"), true);
    shouldBe(microOnly.test("\xE0"), true);

    const unicodeFull = /[\xA0-\uFFFF]/iu;
    shouldBe(unicodeFull.test("k"), true);
    shouldBe(unicodeFull.test("K"), true);
    shouldBe(unicodeFull.test("s"), true);
    shouldBe(unicodeFull.test("S"), true);
    shouldBe(unicodeFull.test("a"), false);

    const canonicalRangeCases = [
        ["[\\xE0-\\xF6]", ["\xC0", "\xD6"], ["\xBF", "\xD7", "\xF7"]],
        ["[\\xD0-\\xF6]", ["\xC0", "\xCF", "\xD0", "\xF6"], ["\xBF", "\xF7", "\xFF"]],
        ["[\\xC0-\\xEA]", ["\xEB", "\xF6"], ["\xBF", "\xF7", "\xFF"]],
        ["[\\xC0-\\xF6]", ["\xC0", "\xF6", "\xF8"], ["\xBF", "\xF7", "\xFF"]],
        ["[\\u0101-\\u0104]", ["\u0100", "\u0105"], ["\u00FF", "\u0106"]],
        ["[\\u0100-\\u0105]", ["\u0100", "\u0105"], ["\u00FF", "\u0106"]],
        ["[\\u013a-\\u013d]", ["\u0139", "\u013e"], ["\u0138", "\u013f"]],
        ["[\\u0139-\\u013e]", ["\u0139", "\u013e"], ["\u0138", "\u013f"]],
    ];
    for (const flags of ["i", "iu"]) {
        for (const [pattern, matches, rejects] of canonicalRangeCases) {
            const re = new RegExp(pattern, flags);
            for (const s of matches)
                shouldBe(re.test(s), true, pattern + "/" + flags);
            for (const s of rejects)
                shouldBe(re.test(s), false, pattern + "/" + flags);
        }
    }
}
