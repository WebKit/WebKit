function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

const codePointAt = String.prototype.codePointAt;

function makeString(codePoint) {
    return String.fromCodePoint(codePoint, codePoint, codePoint, codePoint);
}

// Only codePointAt holds the result of ToString(this) while the index is converted.
for (let i = 0; i < 5; ++i) {
    shouldBe(codePointAt.call({ toString() { return makeString(0x20BB7); } }, {
        valueOf() {
            gc();
            for (let j = 0; j < 1000; ++j)
                makeString(0x1F600);
            return 6;
        }
    }), 0x20BB7);
}

// Converting the index replaces the string's 16-bit StringImpl with an existing 8-bit atom.
{
    const object = { abcdefghijklmnopqrstuvwxyz: 25 };
    const string = $vm.make16BitStringIfPossible("abcdefghijklmnopqrstuvwxyz");
    shouldBe(string.codePointAt({
        valueOf() {
            const index = object[string];
            gc();
            return index;
        }
    }), 0x7A);
}

// The index is not converted when ToString(this) throws.
{
    const error = new Error("toString");
    let caught;
    try {
        codePointAt.call({ toString() { throw error; } }, { valueOf() { throw new Error("valueOf"); } });
    } catch (e) {
        caught = e;
    }
    shouldBe(caught, error);
}
