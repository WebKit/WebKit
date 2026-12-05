//@ requireOptions("--useDollarVM=1")

// Strings whose leading digits are followed by something else. The compiled code stops at the first non-digit and hands the
// digits that it has read to the runtime, so the non-digit is put at every place.

function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(JSON.stringify(message) + ': bad value: ' + String(actual) + ' expected: ' + String(expected));
}

function plus(string) { return +string; }
noInline(plus);
function construct(string) { return Number(string); }
noInline(construct);

// The inline conversion takes 8-bit strings only, so this is not what it is tested against.
function oracle(string) { return Number($vm.make16BitStringIfPossible(string)); }
noInline(oracle);

for (let i = 0; i < testLoopCount * 2; ++i) {
    let string = String(i);
    plus(string);
    construct(string);
}

function check(string, expected) {
    string.charCodeAt(0); // Resolves a rope.
    shouldBe(plus(string), expected, string);
    shouldBe(construct(string), expected, string);
}

// Literal expectations.
for (let [string, expected] of [
    ['/', NaN], [':', NaN], ['1/', NaN], ['1:', NaN], ['/1', NaN], [':1', NaN], ['12345678/', NaN], ['12345678:', NaN], ['1234/5678', NaN], ['1234:5678', NaN],
    ['1.5', 1.5], ['12.5', 12.5], ['123.25', 123.25], ['1234.5', 1234.5], ['12345.5', 12345.5], ['123456.5', 123456.5], ['1234567.5', 1234567.5], ['1.', 1], ['12345678.', 12345678],
    ['0.5', 0.5], ['00.5', 0.5], ['.5', 0.5], ['1.5.5', NaN], ['1..5', NaN],
    ['1e5', 1e5], ['12e3', 12e3], ['1E-3', 1e-3], ['1.5e2', 150], ['1234e+2', 123400], ['12e', NaN], ['12e+', NaN], ['1e400', Infinity], ['1e-400', 0], ['0e5', 0], ['1e100000', Infinity],
    ['42 ', 42], ['42\n', 42], ['42\t\n ', 42], ['42\u00a0', 42], ['42 x', NaN], ['4 2', NaN], [' 42', 42], ['1.5 ', 1.5], ['1.5 x', NaN],
    ['0x1f', 31], ['0X1F', 31], ['0b101', 5], ['0o17', 15], ['0x', NaN], ['0xg', NaN], ['00x1', NaN], ['0b2', NaN], ['0o8', NaN], ['0a', NaN], ['0e', NaN], ['0x1 ', 1], ['10x1', NaN],
    ['-1', -1], ['-0', -0], ['-', NaN], ['+1', 1], ['+', NaN], ['-12345678', -12345678], ['1-', NaN], ['1-2', NaN], ['-1.5', -1.5], ['--1', NaN],
    ['8f3a', NaN], ['1n', NaN], ['1_0', NaN], ['1\0', NaN], ['1\u00b2', NaN], ['\u00b2', NaN], ['a', NaN], ['abc', NaN], ['Infinity', Infinity], ['1Infinity', NaN],
])
    check(string, expected);

// Every character, at every place of a string of every length that the inline conversion takes.
for (let length = 1; length <= 10; ++length) {
    let digits = '9876543210'.slice(0, length);
    for (let place = 0; place < length; ++place) {
        for (let code = 0; code < 256; ++code) {
            let string = [digits.slice(0, place), String.fromCharCode(code), digits.slice(place + 1)].join('');
            check(string, oracle(string));
        }
    }
}
