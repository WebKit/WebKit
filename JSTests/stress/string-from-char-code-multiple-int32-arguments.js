function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error('bad value: ' + actual + ' expected: ' + expected);
}

function two(a, b) {
    return String.fromCharCode(a & 0xff, b >> 1);
}
noInline(two);

function three(a) {
    return String.fromCharCode(a & 0xff, 0x41, (a >> 8) & 0xffff);
}
noInline(three);

function four(v) {
    return String.fromCharCode((v >>> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}
noInline(four);

function five(a) {
    return String.fromCharCode(a | 0, a | 0, a | 0, a | 0, a | 0);
}
noInline(five);

function unmasked(a, b, c) {
    return String.fromCharCode(a, b, c);
}
noInline(unmasked);

var log = [];
var effectfulA = { valueOf() { log.push('a'); return 0x42; } };
var effectfulB = { valueOf() { log.push('b'); return 0x43; } };
function mixed(a, b) {
    return String.fromCharCode(a, b);
}
noInline(mixed);

for (var i = 0; i < testLoopCount; ++i) {
    shouldBe(two(i, i), String.fromCharCode(i & 0xff) + String.fromCharCode(i >> 1));
    var t = three(i * 263);
    shouldBe(t.length, 3);
    shouldBe(t.charCodeAt(0), (i * 263) & 0xff);
    shouldBe(t.charCodeAt(1), 0x41);
    shouldBe(t.charCodeAt(2), ((i * 263) >> 8) & 0xffff);
    var v = (i * 0x01020305) | 0;
    var f = four(v);
    shouldBe(f.length, 4);
    shouldBe(f.charCodeAt(0), (v >>> 24) & 0xFF);
    shouldBe(f.charCodeAt(3), v & 0xFF);
    shouldBe(f, [(v >>> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF].map((c) => String.fromCharCode(c)).join(''));
    shouldBe(five(0x3042 + (i & 7)).length, 5);
    shouldBe(mixed(0x43, 0x44), 'CD');
    var u = unmasked(-1 - (i & 1), 0x10041 + (i & 0xff), (0x3042 + i) | 0x10000);
    shouldBe(u.length, 3);
    shouldBe(u.charCodeAt(0), 0xFFFF - (i & 1));
    shouldBe(u.charCodeAt(1), 0x41 + (i & 0xff));
    shouldBe(u.charCodeAt(2), ((0x3042 + i) | 0x10000) & 0xFFFF);
}

for (var i = 0; i < testLoopCount; ++i) {
    log = [];
    shouldBe(mixed(0x41, effectfulB), 'AC');
    shouldBe(mixed(effectfulA, effectfulB), 'BC');
    shouldBe(log.join(''), 'bab');
    shouldBe(mixed(0x44, 69.5), 'DE');
}
shouldBe(two(1.5, 0x10001 * 2), '\x01\u0001');
shouldBe(four(-1), '\xff\xff\xff\xff');
