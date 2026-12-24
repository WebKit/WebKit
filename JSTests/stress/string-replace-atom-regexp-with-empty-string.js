function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error("bad value: " + JSON.stringify(actual) + " expected: " + JSON.stringify(expected) + " " + message);
}

function escape(pattern) {
    return pattern.replace(/[.*+?^${}()|[\]\\\/]/g, "\\$&");
}

function reference(subject, pattern) {
    var result = "";
    var last = -1;
    var index = 0;
    while (true) {
        var found = subject.indexOf(pattern, index);
        if (found < 0)
            break;
        result += subject.substring(index, found);
        last = found;
        index = found + pattern.length;
    }
    result += subject.substring(index);
    return { result, last };
}

function check(subject, pattern) {
    var regExp = new RegExp(escape(pattern), "g");
    var expected = reference(subject, pattern);
    var lastMatch = RegExp.lastMatch;
    var leftContext = RegExp.leftContext;
    var actual = subject.replace(regExp, "");
    var message = "subject " + JSON.stringify(subject.length > 80 ? subject.substring(0, 80) + "..." : subject) + " pattern " + JSON.stringify(pattern);
    shouldBe(actual, expected.result, message);
    if (expected.last >= 0) {
        shouldBe(RegExp.lastMatch, pattern, message);
        shouldBe(RegExp.leftContext, subject.substring(0, expected.last), message);
    } else {
        shouldBe(RegExp.lastMatch, lastMatch, message);
        shouldBe(RegExp.leftContext, leftContext, message);
    }
}

var filler = "abcdefghijklmnopqrstuvwxyz0123456789_";
function makeSubject(length, seed, alphabet) {
    var result = "";
    for (var i = 0; i < length; ++i) {
        seed = (seed * 1103515245 + 12345) & 0x7fffffff;
        result += alphabet[seed % alphabet.length];
    }
    return result;
}

var patterns = ["ab", "aa", "aaa", "ba", "abc", "a_a", "NQ_VQ", "d1", "abcdefghijklmnopq", "aaaaaaaaaaaaaaaaaaaab", "zz"];
for (var length of [0, 1, 3, 15, 16, 17, 31, 32, 33, 63, 64, 65, 80, 127, 128, 129, 4096]) {
    for (var alphabet of ["ab", "abc", "a_b", filler, "aaaaaaaab"]) {
        var subject = makeSubject(length, length * 31 + alphabet.length, alphabet);
        for (var pattern of patterns)
            check(subject, pattern);
    }
}

// Matches at both ends, back to back, and inside the last 16 + pattern length characters.
for (var pattern of ["ab", "xyz", "NQ_VQ", "0123456789abcdefghij"]) {
    for (var gap = 0; gap < 40; ++gap) {
        var piece = pattern + "-".repeat(gap);
        check(piece.repeat(5), pattern);
        check("-".repeat(gap) + pattern, pattern);
        check(pattern + "-".repeat(gap), pattern);
        check("-".repeat(100) + pattern + "-".repeat(gap) + pattern, pattern);
    }
}

// First / last character candidates that do not match. Too many of them with no occurrence in between make the scan
// hand over to the general searcher.
for (var count of [1, 15, 16, 17, 40, 200]) {
    check("a-b".repeat(count) + "aXb" + "a-b".repeat(count) + "aXb", "aXb");
    check("aXb" + "a-b".repeat(count) + "aXbaXb" + "a-b".repeat(3), "aXb");
    check(("a--b" + "x".repeat(count % 13)).repeat(count) + "a-Xb", "a-Xb");
}
var atom = "a---b";
var nearMiss = "a-x-b";
check(nearMiss.repeat(400), atom);
check((nearMiss.repeat(10) + atom).repeat(40), atom);
check((atom + "x".repeat(20)).repeat(100) + nearMiss.repeat(20) + atom + nearMiss.repeat(3), atom);
// An occurrence overlaps the false candidate at which the scan hands over.
for (var pad = 0; pad < 70; ++pad)
    check("-".repeat(pad) + "a-b".repeat(16) + "aabb" + "-".repeat(pad), "abb");
check(("ab".repeat(30) + "ac").repeat(100), "abababac");
check("ab".repeat(2000) + "abc", "ababc");

// A 16-bit subject or pattern takes the general searcher.
check("\u3042ab\u3044ab" + filler.repeat(10) + "ab", "ab");
check("x\u3042yx\u3042y" + filler, "x\u3042y");

for (var i = 0; i < testLoopCount / 500; ++i)
    check(makeSubject(500, i, filler + "NQ_VQ"), "NQ_VQ");
