function shouldBe(actual, expected, msg) {
    if (actual !== expected)
        throw new Error((msg ? msg + ': ' : '') + 'bad value: ' + actual + ' expected: ' + expected);
}

const reDelimiter = /[ :;()@]/g;
const reEuro = /\u20AC/g;
const reNegativeOffset = /<([^>]+?)>[\s\S]*?<\/\1>/g;

function findNext(re, s, pos) {
    re.lastIndex = pos;
    const hit = re.test(s);
    return hit ? re.lastIndex : -1;
}
noInline(findNext);

// Every subject is a 16-bit string, 8 code units per vector. U+2014 pads them: its low byte 0x14
// matches nothing below, and its high byte 0x20 is ' ', which the search must ignore.
const pad = "\u2014";
const cases = [];
function add(re, s, expected, msg) {
    cases.push([re, s, expected, msg]);
}

add(reDelimiter, pad.repeat(16), -1, "all U+2014");
// U+203A has low byte ':', so lane 0 of the 2nd vector is a false positive the full compare rejects.
add(reDelimiter, "aaaaaaaa\u203Aaaaaaaa:end", 17, "U+203A then colon");
// 0xBA & 0x7F is ':'.
add(reDelimiter, pad.repeat(3) + "\u00BA" + pad.repeat(4) + ";", 9, "U+00BA then semicolon");
// A false positive in the scalar tail re-enters the search, which must recompute the vector loop bound.
add(reDelimiter, pad.repeat(9) + "\u203A:" + pad, 11, "U+203A in scalar tail");
for (let pos = 0; pos < 16; ++pos)
    add(reDelimiter, pad.repeat(pos) + ":" + pad.repeat(8), pos + 1, "lane " + pos);
// Lane 7 of the last vector when pos % 8 == 7, the scalar tail otherwise.
for (let pos = 1; pos < 17; ++pos)
    add(reDelimiter, pad.repeat(pos) + ":", pos + 1, "last " + pos);
add(reDelimiter, pad + "ab:c", 4, "short hit");
add(reDelimiter, pad + "abc", -1, "short miss");

// U+20AC's low byte 0xAC has a high nibble above 7.
for (let pos = 0; pos < 16; ++pos)
    add(reEuro, pad.repeat(pos) + "\u20AC" + pad.repeat(8), pos + 1, "U+20AC lane " + pos);

// This pattern loads each vector 6 code units before the current index, so a hit in a late lane can
// move the index past the end of the string.
add(reNegativeOffset, pad.repeat(12) + "<b>hi</b>" + pad.repeat(4), 21, "negative baseOffset hit");
add(reNegativeOffset, pad.repeat(18) + "<x", -1, "negative baseOffset miss");
add(reNegativeOffset, pad.repeat(14) + "<x", -1, "hit past the end in lane 6");
add(reNegativeOffset, pad.repeat(15) + "<" + pad.repeat(4), -1, "hit past the end in lane 7");
add(reNegativeOffset, pad.repeat(16) + "<x></x>", 23, "scalar tail hit");
// U+203C has low byte '<'.
add(reNegativeOffset, pad.repeat(4) + "\u203C" + pad.repeat(4) + "<b></b>" + pad.repeat(8), 16, "U+203C then tag");
for (let pos = 0; pos < 16; ++pos)
    add(reNegativeOffset, pad.repeat(pos) + "<b></b>" + pad.repeat(8), pos + 7, "tag lane " + pos);

for (let i = 0; i < testLoopCount; ++i) {
    for (const [re, s, expected, msg] of cases)
        shouldBe(findNext(re, s, 0), expected, msg);
}
