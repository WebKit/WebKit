//@ skip if $secAccel4Removed
// Every valid property offset's byte displacement must fit in an int32.

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: expected " + expected + ", got " + actual);
}

const INT32_MIN = -2147483648;
const INT32_MAX = 2147483647;
const firstOutOfLineOffset = 64;
const maxPropertyOffset = $vm.maxPropertyOffset();

for (const offset of [firstOutOfLineOffset, firstOutOfLineOffset + 1, 2000, 0x1000000, maxPropertyOffset - 1, maxPropertyOffset]) {
    const displacement = $vm.propertyOffsetByteDisplacement(offset);
    shouldBe(displacement, -8 * (offset - 62));
    if (displacement < INT32_MIN)
        throw new Error("displacement " + displacement + " for offset " + offset + " does not fit in int32");
}

for (let offset = 0; offset < firstOutOfLineOffset; ++offset) {
    const displacement = $vm.propertyOffsetByteDisplacement(offset);
    if (!(displacement > 0 && displacement <= INT32_MAX))
        throw new Error("displacement " + displacement + " for inline offset " + offset + " is out of range");
}

// Must not wrap.
shouldBe($vm.propertyOffsetByteDisplacement(2 ** 28 + 63), -0x80000008);

const object = [];
for (let i = 0; i < 2000; ++i)
    object["p" + i] = i;

function put(object, value) { object.p1999 = value; }
function get(object) { return object.p1999; }
noInline(put);
noInline(get);

for (let i = 0; i < testLoopCount; ++i) {
    put(object, i);
    shouldBe(get(object), i);
}
put(object, 7.7);
shouldBe(Reflect.get(object, "p1999"), 7.7);
