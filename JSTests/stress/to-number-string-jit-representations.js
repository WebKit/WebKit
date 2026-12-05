//@ requireOptions("--useDollarVM=1")

// The same compiled code gets every representation of a string: flat and rope, 8-bit and 16-bit, of every length around
// the limits of the inline conversion.

function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(message + ': bad value: ' + String(actual) + ' expected: ' + String(expected));
}

function flat(string) { return string; }
noInline(flat);
function wide(string) { return $vm.make16BitStringIfPossible(string); }
noInline(wide);
function rope(string) {
    let half = string.length >> 1;
    return string.substring(0, half) + string.substring(half);
}
noInline(rope);
function wideRope(string) {
    let half = string.length >> 1;
    return $vm.make16BitStringIfPossible(string.substring(0, half)) + string.substring(half);
}
noInline(wideRope);
function substring(string) {
    let flatBase = 'abcdefgh' + string + 'ijklmnop';
    flatBase.indexOf('~'); // Flattens it, so that the result is a substring rope.
    return flatBase.substring(8, 8 + string.length);
}
noInline(substring);

if (!isRope(rope('1234')) || !isRope(wideRope('1234')) || !isRope(substring('1234')))
    throw new Error('not a rope');
if (is8BitString(wide('1234')))
    throw new Error('not 16-bit');

let representations = [flat, wide, rope, wideRope, substring];

function plus(string) { return +string; }
noInline(plus);
function construct(string) { return Number(string); }
noInline(construct);
function multiply(string) { return string * 3; }
noInline(multiply);

let texts = ['', '5', '42', '217', '4096', '65535', '123456', '7654321', '12345678', '123456789', '999999999', '1234567890', '9999999999', '12345678901', '0', '00', '007', '000000000', '0000000000'];
// Every length, with a different digit at each place.
for (let length = 1; length <= 12; ++length) {
    let text = '';
    for (let i = 0; i < length; ++i)
        text += (length + i * 3) % 10;
    text.charCodeAt(0);
    texts.push(text);
}

function test(convert, factor) {
    // Compile for flat strings of decimal digits only, and then give everything else to the finished code.
    for (let i = 0; i < testLoopCount * 2; ++i)
        convert(String(i));
    for (let represent of representations) {
        for (let text of texts) {
            let expected = (text === '' ? 0 : parseInt(text, 10)) * factor;
            shouldBe(convert(represent(text)), expected, convert.name + ' ' + represent.name + ' ' + JSON.stringify(text));
        }
    }
}
test(plus, 1);
test(construct, 1);
test(multiply, 3);
