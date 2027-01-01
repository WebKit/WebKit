// Set operations on class strings compare the strings after case folding when ignoring case,
// and have to work when an operand contains duplicates or combines several lists of strings.

function test(pattern, flags, input, expected) {
    const actual = new RegExp(pattern, flags).test(input);
    if (actual !== expected)
        throw new Error(`/${pattern}/${flags}.test(${JSON.stringify(input)}): expected ${expected} but got ${actual}`);
}

function testAll(pattern, flags, inputs, expected) {
    for (const input of inputs)
        test(pattern, flags, input, expected);
}

// Subtraction when ignoring case.
testAll("^[\\q{ab}--\\q{AB}]$", "vi", ["ab", "AB", "aB", "Ab"], false);
testAll("^[\\q{ab|cd}--\\q{AB}]$", "vi", ["cd", "CD"], true);
testAll("^[\\q{ab|AB}--\\q{ab}]$", "vi", ["ab", "AB"], false);
testAll("^[[\\q{ab}]--[\\q{AB}]]$", "vi", ["ab", "AB"], false);
test("^[\\q{ab}--\\q{AB}]$", "v", "ab", true);
test("^[\\q{ab}--\\q{AB}]$", "v", "AB", false);

// Intersection when ignoring case.
testAll("^[\\q{ab}&&\\q{AB}]$", "vi", ["ab", "AB", "aB", "Ab"], true);
testAll("^[\\q{ab|AB}&&\\q{aB}]$", "vi", ["ab", "AB", "aB", "Ab"], true);
testAll("^[\\q{ab|cd}&&\\q{AB}]$", "vi", ["cd", "CD"], false);
testAll("^[\\q{ab}&&\\q{AB}]$", "v", ["ab", "AB"], false);

// Union still matches every case variant.
testAll("^[\\q{ab|AB}\\q{aB}]$", "vi", ["ab", "AB", "aB", "Ab"], true);

// Modifiers.
testAll("^(?i:[\\q{ab}--\\q{AB}])$", "v", ["ab", "AB"], false);
testAll("^(?i:[\\q{ab}&&\\q{AB}])$", "v", ["ab", "AB"], true);
test("^(?-i:[\\q{ab}--\\q{AB}])$", "vi", "ab", true);
test("^(?-i:[\\q{ab}&&\\q{AB}])$", "vi", "ab", false);

// Characters with more than two case variants: U+017F folds to s, U+212A folds to k, and U+03C2 and U+03A3 fold to U+03C3.
testAll("^[\\q{sk}--\\q{\u017F\u212A}]$", "vi", ["sk", "SK", "\u017F\u212A"], false);
testAll("^[\\q{SK}&&\\q{\u017F\u212A}]$", "vi", ["sk", "SK", "\u017F\u212A"], true);
testAll("^[\\q{\u03C3\u03C2}--\\q{\u03A3\u03A3}]$", "vi", ["\u03C3\u03C2", "\u03A3\u03A3"], false);

// Characters outside the BMP.
testAll("^[\\q{\u{10400}\u{10401}}--\\q{\u{10428}\u{10429}}]$", "vi", ["\u{10400}\u{10401}", "\u{10428}\u{10429}"], false);
testAll("^[\\q{\u{10400}\u{10401}}&&\\q{\u{10428}\u{10429}}]$", "vi", ["\u{10400}\u{10401}", "\u{10428}\u{10429}"], true);

// Properties of strings. RGI_Emoji contains U+24C2 U+FE0F, and U+24C2 folds to U+24DC.
testAll("^[\\p{RGI_Emoji}--\\q{\u24DC\uFE0F}]$", "vi", ["\u24C2\uFE0F", "\u24DC\uFE0F"], false);
testAll("^[\\p{RGI_Emoji}&&\\q{\u24DC\uFE0F}]$", "vi", ["\u24C2\uFE0F", "\u24DC\uFE0F"], true);
test("^[\\p{RGI_Emoji}--\\q{\u24DC\uFE0F}]$", "v", "\u24C2\uFE0F", true);

// Duplicates in one operand, without ignoring case.
test("^[\\q{ab|ab}--\\q{ab}]$", "v", "ab", false);
test("^[\\q{ab|ab|cd}--\\q{ab}]$", "v", "cd", true);
test("^[\\q{ab|ab}&&\\q{ab}]$", "v", "ab", true);

// Operands that combine several properties of strings.
const keycap = "1\uFE0F\u20E3";
const flag = "\u{1F1EF}\u{1F1F5}";
test("^[[\\p{Emoji_Keycap_Sequence}\\p{Emoji_Keycap_Sequence}]--\\p{Emoji_Keycap_Sequence}]$", "v", keycap, false);
test("^[[\\p{RGI_Emoji_Flag_Sequence}\\p{Emoji_Keycap_Sequence}]--\\p{Emoji_Keycap_Sequence}]$", "v", keycap, false);
test("^[[\\p{RGI_Emoji_Flag_Sequence}\\p{Emoji_Keycap_Sequence}]--\\p{Emoji_Keycap_Sequence}]$", "v", flag, true);
test("^[[\\p{RGI_Emoji_Flag_Sequence}\\p{Emoji_Keycap_Sequence}]&&\\p{Emoji_Keycap_Sequence}]$", "v", keycap, true);
test("^[[\\p{RGI_Emoji_Flag_Sequence}\\p{Emoji_Keycap_Sequence}]&&\\p{Emoji_Keycap_Sequence}]$", "v", flag, false);
test("^[[\\q{zz}\\p{Emoji_Keycap_Sequence}]&&\\p{Emoji_Keycap_Sequence}]$", "v", keycap, true);
