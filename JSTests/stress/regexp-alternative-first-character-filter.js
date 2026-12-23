function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error('bad value: ' + actual + ' expected: ' + expected);
}

const expectations = [
["--|\\+\\+|=>|\\.{3}|\\??\\.(?!\\d)|(?:&&|\\|\\||\\?\\?|[+\\-%&|^]|\\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\\/(?![\\/*]))=?|[?~,:;[\\](){}]","y",0,"-,1:?.,2:.,-,-,5:??,6:?,-,-,-,10:=>,11:>,-,13:(,-,15:),-,17:...,18:.,19:.,-,-,-,-,-,25:>>>=,26:>>=,27:>=,28:=,-,-,-,32:!=,33:=,-,-,-"],
["--|\\+\\+|=>|\\.{3}|\\??\\.(?!\\d)|(?:&&|\\|\\||\\?\\?|[+\\-%&|^]|\\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\\/(?![\\/*]))=?|[?~,:;[\\](){}]","y",1,"-,1:?.,2:.,-,-,5:??,6:?,-,-,-,10:=>,11:>,-,13:(,-,15:),-,17:...,18:.,19:.,-,-,-,-,-,25:>>>=,26:>>=,27:>=,28:=,-,-,-,32:!=,33:=,-,-,-,-"],
["--|\\+\\+|=>|\\.{3}|\\??\\.(?!\\d)|(?:&&|\\|\\||\\?\\?|[+\\-%&|^]|\\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\\/(?![\\/*]))=?|[?~,:;[\\](){}]","g",0,"1:?.,1:?.,2:.,5:??,5:??,5:??,6:?,10:=>,10:=>,10:=>,10:=>,11:>,13:(,13:(,15:),15:),17:...,17:...,18:.,19:.,25:>>>=,25:>>>=,25:>>>=,25:>>>=,25:>>>=,25:>>>=,26:>>=,27:>=,28:=,32:!=,32:!=,32:!=,32:!=,33:=,-,-,-"],
["--|\\+\\+|=>|\\.{3}|\\??\\.(?!\\d)|(?:&&|\\|\\||\\?\\?|[+\\-%&|^]|\\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\\/(?![\\/*]))=?|[?~,:;[\\](){}]","g",1,"1:?.,1:?.,2:.,5:??,5:??,5:??,6:?,10:=>,10:=>,10:=>,10:=>,11:>,13:(,13:(,15:),15:),17:...,17:...,18:.,19:.,25:>>>=,25:>>>=,25:>>>=,25:>>>=,25:>>>=,25:>>>=,26:>>=,27:>=,28:=,32:!=,32:!=,32:!=,32:!=,33:=,-,-,-,-"],
["--|\\+\\+|=>|\\.{3}|\\??\\.(?!\\d)|(?:&&|\\|\\||\\?\\?|[+\\-%&|^]|\\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\\/(?![\\/*]))=?|[?~,:;[\\](){}]","",0,"1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?."],
["--|\\+\\+|=>|\\.{3}|\\??\\.(?!\\d)|(?:&&|\\|\\||\\?\\?|[+\\-%&|^]|\\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\\/(?![\\/*]))=?|[?~,:;[\\](){}]","",1,"1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?.,1:?."],
["(?:foo|bar)baz|x?yz|[0-9]+","y",0,"-,-,-,-,-,-,-,7:barbaz,-,-,-,-,-,-,14:yz,-,-,17:xyz,18:yz,-,-,21:42,22:2,-,-,-,-,-,-,-,-"],
["(?:foo|bar)baz|x?yz|[0-9]+","y",1,"-,-,-,-,-,-,-,7:barbaz,-,-,-,-,-,-,14:yz,-,-,17:xyz,18:yz,-,-,21:42,22:2,-,-,-,-,-,-,-,-,-"],
["(?:foo|bar)baz|x?yz|[0-9]+","g",0,"7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,14:yz,14:yz,14:yz,14:yz,14:yz,14:yz,14:yz,17:xyz,17:xyz,17:xyz,18:yz,21:42,21:42,21:42,22:2,-,-,-,-,-,-,-,-"],
["(?:foo|bar)baz|x?yz|[0-9]+","g",1,"7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,7:barbaz,14:yz,14:yz,14:yz,14:yz,14:yz,14:yz,14:yz,17:xyz,17:xyz,17:xyz,18:yz,21:42,21:42,21:42,22:2,-,-,-,-,-,-,-,-,-"],
["(?:foo|bar)baz|x?yz|[0-9]+","i",0,"0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz"],
["(?:foo|bar)baz|x?yz|[0-9]+","i",1,"0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz,0:FOObaz"],
["(?:foo|bar)baz|x?yz|[0-9]+","iy",0,"0:FOObaz,-,-,-,-,-,-,7:barbaz,-,-,-,-,-,-,14:yz,-,-,17:xyz,18:yz,-,-,21:42,22:2,-,24:Barbaz,-,-,-,-,-,-"],
["(?:foo|bar)baz|x?yz|[0-9]+","iy",1,"0:FOObaz,-,-,-,-,-,-,7:barbaz,-,-,-,-,-,-,14:yz,-,-,17:xyz,18:yz,-,-,21:42,22:2,-,24:Barbaz,-,-,-,-,-,-,-"],
["(?:ab|cd)?ef|gh","y",0,"0:abef,-,2:ef,-,-,5:cdef,-,7:ef,-,-,10:ef,-,-,13:gh,-,-,-,17:gh,-,-"],
["(?:ab|cd)?ef|gh","y",1,"0:abef,-,2:ef,-,-,5:cdef,-,7:ef,-,-,10:ef,-,-,13:gh,-,-,-,17:gh,-,-,-"],
["(?:ab|cd)?ef|gh","g",0,"0:abef,2:ef,2:ef,5:cdef,5:cdef,5:cdef,7:ef,7:ef,10:ef,10:ef,10:ef,13:gh,13:gh,13:gh,17:gh,17:gh,17:gh,17:gh,-,-"],
["(?:ab|cd)?ef|gh","g",1,"0:abef,2:ef,2:ef,5:cdef,5:cdef,5:cdef,7:ef,7:ef,10:ef,10:ef,10:ef,13:gh,13:gh,13:gh,17:gh,17:gh,17:gh,17:gh,-,-,-"],
["(?=a)\\w+|(?:c|d)e|b","y",0,"0:abc,1:b,-,-,4:ce,-,-,7:de,-,-,10:b,-"],
["(?=a)\\w+|(?:c|d)e|b","y",1,"0:abc,1:b,-,-,4:ce,-,-,7:de,-,-,10:b,-,-"],
["(?=a)\\w+|(?:c|d)e|b","g",0,"0:abc,1:b,4:ce,4:ce,4:ce,7:de,7:de,7:de,10:b,10:b,10:b,-"],
["(?=a)\\w+|(?:c|d)e|b","g",1,"0:abc,1:b,4:ce,4:ce,4:ce,7:de,7:de,7:de,10:b,10:b,10:b,-,-"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","y",0,"0:\u00e9x,-,-,3:\u00fcx,-,-,6:\u0100b,-,-,9:ab,-,-,12:c,-"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","y",1,"0:\u00e9x,-,-,3:\u00fcx,-,-,6:\u0100b,-,-,9:ab,-,-,12:c,-,-"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","g",0,"0:\u00e9x,3:\u00fcx,3:\u00fcx,3:\u00fcx,6:\u0100b,6:\u0100b,6:\u0100b,9:ab,9:ab,9:ab,12:c,12:c,12:c,-"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","g",1,"0:\u00e9x,3:\u00fcx,3:\u00fcx,3:\u00fcx,6:\u0100b,6:\u0100b,6:\u0100b,9:ab,9:ab,9:ab,12:c,12:c,12:c,-,-"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","u",0,"0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","u",1,"0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x,0:\u00e9x"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","uy",0,"0:\u00e9x,-,-,3:\u00fcx,-,-,6:\u0100b,-,-,9:ab,-,-,12:c,-"],
["(?:\\u00e9|\\u00fc)x|(?:\\u0100|a)b|c","uy",1,"0:\u00e9x,-,-,3:\u00fcx,-,-,6:\u0100b,-,-,9:ab,-,-,12:c,-,-"],
["(?:[^a]|b)c|a","y",0,"0:a,-,-,3:bc,-,-,6:xc,-,-,9:a,-"],
["(?:[^a]|b)c|a","y",1,"0:a,-,-,3:bc,-,-,6:xc,-,-,9:a,-,-"],
["(?:[^a]|b)c|a","g",0,"0:a,3:bc,3:bc,3:bc,6:xc,6:xc,6:xc,9:a,9:a,9:a,-"],
["(?:[^a]|b)c|a","g",1,"0:a,3:bc,3:bc,3:bc,6:xc,6:xc,6:xc,9:a,9:a,9:a,-,-"],
["(?:aa|a)(?:bb|b)|ccc","y",0,"0:aabb,1:abb,-,-,-,5:abb,-,-,-,9:ab,-,-,12:ccc,-,-,-,-,-,-"],
["(?:aa|a)(?:bb|b)|ccc","y",1,"0:aabb,1:abb,-,-,-,5:abb,-,-,-,9:ab,-,-,12:ccc,-,-,-,-,-,-,-"],
["(?:aa|a)(?:bb|b)|ccc","g",0,"0:aabb,1:abb,5:abb,5:abb,5:abb,5:abb,9:ab,9:ab,9:ab,9:ab,12:ccc,12:ccc,12:ccc,-,-,-,-,-,-"],
["(?:aa|a)(?:bb|b)|ccc","g",1,"0:aabb,1:abb,5:abb,5:abb,5:abb,5:abb,9:ab,9:ab,9:ab,9:ab,12:ccc,12:ccc,12:ccc,-,-,-,-,-,-,-"],
];

function run(re, subject) {
    const results = [];
    for (let i = 0; i <= subject.length; ++i) {
        re.lastIndex = i;
        const m = re.exec(subject);
        results.push(m ? m.index + ":" + m[0] : "-");
    }
    return results.join(",");
}

const cases = [
    [String.raw`--|\+\+|=>|\.{3}|\??\.(?!\d)|(?:&&|\|\||\?\?|[+\-%&|^]|\*{1,2}|<{1,2}|>{1,3}|!=?|={1,2}|\/(?![\/*]))=?|[?~,:;[\](){}]`, ["y", "g", ""], "a?.b ?? c => (d) ... x.1 >>>= y != z"],
    [String.raw`(?:foo|bar)baz|x?yz|[0-9]+`, ["y", "g", "i", "iy"], "FOObaz barbaz yz xyz 42 Barbaz"],
    [String.raw`(?:ab|cd)?ef|gh`, ["y", "g"], "abef cdef ef gh xgh"],
    [String.raw`(?=a)\w+|(?:c|d)e|b`, ["y", "g"], "abc ce de b"],
    [String.raw`(?:\u00e9|\u00fc)x|(?:\u0100|a)b|c`, ["y", "g", "u", "uy"], "\u00e9x \u00fcx \u0100b ab c"],
    [String.raw`(?:[^a]|b)c|a`, ["y", "g"], "ac bc xc a"],
    [String.raw`(?:aa|a)(?:bb|b)|ccc`, ["y", "g"], "aabb abb ab ccc cc"],
];

const inputs = new Map;
for (const [pattern, , input] of cases)
    inputs.set(pattern, input);

const compiledExpectations = expectations.map(([pattern, flags, extended, expected]) => {
    const input = inputs.get(pattern);
    return [new RegExp(pattern, flags), extended ? input + "\u2028" : input, expected];
});

for (let iteration = 0; iteration < testLoopCount; iteration += 500) {
    for (const [re, subject, expected] of compiledExpectations)
        shouldBe(run(re, subject), expected);
}

function matchWithCaptures(re, subject) {
    const m = re.exec(subject);
    if (!m)
        return null;
    const parts = [String(m.index)];
    for (let i = 0; i < m.length; ++i)
        parts.push(m[i] === undefined ? "undefined" : m[i]);
    return parts.join("|");
}

function checkBothWidths(re, subject, expected) {
    shouldBe(matchWithCaptures(re, subject), expected);
    shouldBe(matchWithCaptures(re, subject + "\u2028"), expected);
}

// Characters outside Latin-1 always reach the alternative, including case folds into ASCII.
for (let iteration = 0; iteration < testLoopCount; ++iteration) {
    shouldBe(/(?:k|z)?x|q/iu.exec("\u212ax")?.[0], "\u212ax");
    shouldBe(/(?:\u212a|z)a|kb|w/iu.exec("Kb")?.[0], "Kb");
    shouldBe(/(?:\u212a|z)a|kb|w/iu.exec("ka")?.[0], "ka");
    shouldBe(/(?:s|z)?x|q/iu.exec("\u017fx")?.[0], "\u017fx");
    shouldBe(/(?:\u00b5|z)x|q/i.exec("\u03bcx")?.[0], "\u03bcx");
    shouldBe(/(?:\u00ff|z)x|q/i.exec("\u0178x")?.[0], "\u0178x");
    shouldBe(/(?<=a)b|(?:c|d)?e|f/.exec("abe")?.[0], "b");
    shouldBe(/(?:\u{1F600}|a)b|c/u.exec("\u{1F600}b")?.[0], "\u{1F600}b");
}

// Fixed-count CharacterClass followed by fixed-count PatternCharacter inside filtered alternatives.
for (let iteration = 0; iteration < testLoopCount; iteration += 500) {
    checkBothWidths(/(?:[0-9]a|b)|c/, "5a", "0|5a");
    checkBothWidths(/(?:[0-9]a|b)|c/, "b", "0|b");
    checkBothWidths(/(?:[0-9]a|b)|c/, "c", "0|c");
    checkBothWidths(/(?:[0-9]a|b)|c/, "x", null);

    checkBothWidths(/(?:[a-z]b|c)|z/, "ab", "0|ab");
    checkBothWidths(/(?:[a-z]b|c)|z/, "mb", "0|mb");
    checkBothWidths(/(?:[a-z]b|c)|z/, "0b", null);
    checkBothWidths(/(?:[a-z]b|c)|z/, "z", "0|z");

    checkBothWidths(/x?[a-z]b|z/, "ab", "0|ab");
    checkBothWidths(/x?[a-z]b|z/, "xab", "0|xab");
    checkBothWidths(/x?[a-z]b|z/, "0b", null);
    checkBothWidths(/x?[a-z]b|z/, "z", "0|z");

    checkBothWidths(/\b[a-z]x|bar/, "ax", "0|ax");
    checkBothWidths(/\b[a-z]x|bar/, " ax", "1|ax");
    checkBothWidths(/\b[a-z]x|bar/, "bar", "0|bar");
    checkBothWidths(/\b[a-z]x|bar/, "0x", null);

    checkBothWidths(/^[a-z]x|bar/, "ax", "0|ax");
    checkBothWidths(/^[a-z]x|bar/, " bar", "1|bar");
    checkBothWidths(/^[a-z]x|bar/, "0x", null);

    checkBothWidths(/(?=a)[a-z]b|z/, "ab", "0|ab");
    checkBothWidths(/(?=a)[a-z]b|z/, "bb", null);
    checkBothWidths(/(?=a)[a-z]b|z/, "z", "0|z");

    checkBothWidths(/(?:\u00e9a|z)|w/i, "\u00e9a", "0|\u00e9a");
    checkBothWidths(/(?:\u00e9a|z)|w/i, "\u00c9A", "0|\u00c9A");
    checkBothWidths(/(?:\u00e9a|z)|w/i, "w", "0|w");
    checkBothWidths(/(?:\u00e9a|z)|w/i, "xa", null);

    checkBothWidths(/(?:k1|z)|w/iu, "k1", "0|k1");
    checkBothWidths(/(?:k1|z)|w/iu, "K1", "0|K1");
    checkBothWidths(/(?:k1|z)|w/iu, "\u212a1", "0|\u212a1");
    checkBothWidths(/(?:k1|z)|w/iu, "x1", null);
}

// Filtered last alternatives (trampoline, sticky, fixed-size delta == 1) and onceThrough chains.
const lastAltExpectations = [
    ["foo|(?:ab|cd)?ef", "", "xx foo abef cdef ef zz", "3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo"],
    ["foo|(?:ab|cd)?ef", "g", "xx foo abef cdef ef zz", "3:foo,3:foo,3:foo,3:foo,7:abef,7:abef,7:abef,7:abef,9:ef,9:ef,12:cdef,12:cdef,12:cdef,14:ef,14:ef,17:ef,17:ef,17:ef,-,-,-,-,-"],
    ["foo|(?:ab|cd)?ef", "y", "xx foo abef cdef ef zz", "-,-,-,3:foo,-,-,-,7:abef,-,9:ef,-,-,12:cdef,-,14:ef,-,-,17:ef,-,-,-,-,-"],
    ["foo|x?yz", "", "xx foo xyz yz zz", "3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo,3:foo"],
    ["foo|x?yz", "g", "xx foo xyz yz zz", "3:foo,3:foo,3:foo,3:foo,7:xyz,7:xyz,7:xyz,7:xyz,8:yz,11:yz,11:yz,11:yz,-,-,-,-,-"],
    ["foo|x?yz", "y", "xx foo xyz yz zz", "-,-,-,3:foo,-,-,-,7:xyz,8:yz,-,-,11:yz,-,-,-,-,-"],
    ["ab|(?:cd|ef)g", "", "xx ab cdg efg zz", "3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab,3:ab"],
    ["ab|(?:cd|ef)g", "g", "xx ab cdg efg zz", "3:ab,3:ab,3:ab,3:ab,6:cdg,6:cdg,6:cdg,10:efg,10:efg,10:efg,10:efg,-,-,-,-,-,-"],
    ["ab|(?:cd|ef)g", "y", "xx ab cdg efg zz", "-,-,-,3:ab,-,-,6:cdg,-,-,-,10:efg,-,-,-,-,-,-"],
];

const compiledLastAltExpectations = lastAltExpectations.map(([pattern, flags, subject, expected]) => [
    new RegExp(pattern, flags),
    flags,
    subject,
    expected,
    flags === "" ? expected + "," + expected.split(",")[0] : expected + ",-",
]);

for (let iteration = 0; iteration < testLoopCount; iteration += 500) {
    for (const [re, , subject, expected, extendedExpected] of compiledLastAltExpectations) {
        shouldBe(run(re, subject), expected);
        shouldBe(run(re, subject + "\u2028"), extendedExpected);
    }

    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "foobaz", "0|foobaz");
    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "barbaz", "0|barbaz");
    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "xyz", "0|xyz");
    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "yz", "0|yz");
    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "xxfoobaz", null);
    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "xxyz", null);
    checkBothWidths(/^(?:foo|bar)baz|^x?yz/, "zz", null);

    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "abe", "0|abe");
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "cde", "0|cde");
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "xyz", "0|xyz");
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "yz", "0|yz");
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "xxpqt", "2|pqt");
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "xxrst", "2|rst");
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "xxabe", null);
    checkBothWidths(/^(?:ab|cd)e|^x?yz|(?:pq|rs)t/, "zz", null);
}

// Capture cleanup and backreferences across filtered alternatives.
for (let iteration = 0; iteration < testLoopCount; iteration += 500) {
    checkBothWidths(/(a)b|(?:x|y)z|ac/, "ab", "0|ab|a");
    checkBothWidths(/(a)b|(?:x|y)z|ac/, "xz", "0|xz|undefined");
    checkBothWidths(/(a)b|(?:x|y)z|ac/, "yz", "0|yz|undefined");
    checkBothWidths(/(a)b|(?:x|y)z|ac/, "ac", "0|ac|undefined");
    checkBothWidths(/(a)b|(?:x|y)z|ac/, "zz", null);

    checkBothWidths(/(a)b|(?:x|y)z|a\1c/, "ab", "0|ab|a");
    checkBothWidths(/(a)b|(?:x|y)z|a\1c/, "xz", "0|xz|undefined");
    checkBothWidths(/(a)b|(?:x|y)z|a\1c/, "ac", "0|ac|undefined");
    checkBothWidths(/(a)b|(?:x|y)z|a\1c/, "aac", "1|ac|undefined");

    checkBothWidths(/(a)b|(?:(c)|d)e|af/, "ab", "0|ab|a|undefined");
    checkBothWidths(/(a)b|(?:(c)|d)e|af/, "ce", "0|ce|undefined|c");
    checkBothWidths(/(a)b|(?:(c)|d)e|af/, "de", "0|de|undefined|undefined");
    checkBothWidths(/(a)b|(?:(c)|d)e|af/, "af", "0|af|undefined|undefined");

    checkBothWidths(/(foo|bar)baz|(x)?yz|([0-9]+)/, "foobaz", "0|foobaz|foo|undefined|undefined");
    checkBothWidths(/(foo|bar)baz|(x)?yz|([0-9]+)/, "barbaz", "0|barbaz|bar|undefined|undefined");
    checkBothWidths(/(foo|bar)baz|(x)?yz|([0-9]+)/, "xyz", "0|xyz|undefined|x|undefined");
    checkBothWidths(/(foo|bar)baz|(x)?yz|([0-9]+)/, "yz", "0|yz|undefined|undefined|undefined");
    checkBothWidths(/(foo|bar)baz|(x)?yz|([0-9]+)/, "42", "0|42|undefined|undefined|42");
    checkBothWidths(/(foo|bar)baz|(x)?yz|([0-9]+)/, "zz", null);

    checkBothWidths(/(foo|bar)baz|(?:c|d)?e|(foo)qux/, "foobaz", "0|foobaz|foo|undefined");
    checkBothWidths(/(foo|bar)baz|(?:c|d)?e|(foo)qux/, "ce", "0|ce|undefined|undefined");
    checkBothWidths(/(foo|bar)baz|(?:c|d)?e|(foo)qux/, "de", "0|de|undefined|undefined");
    checkBothWidths(/(foo|bar)baz|(?:c|d)?e|(foo)qux/, "e", "0|e|undefined|undefined");
    checkBothWidths(/(foo|bar)baz|(?:c|d)?e|(foo)qux/, "fooqux", "0|fooqux|undefined|foo");
    checkBothWidths(/(foo|bar)baz|(?:c|d)?e|(foo)qux/, "zz", null);
}
