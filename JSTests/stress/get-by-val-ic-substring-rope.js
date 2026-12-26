function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected: ${expected}`);
}

function getInBaseline(base, index) {
    return base[index];
}
noInline(getInBaseline);
noDFG(getInBaseline);

function getPolymorphic(base, index) {
    return base[index];
}
noInline(getPolymorphic);

const cases = [];
function addCase(string, expected) {
    shouldBe(isRope(string), true);
    const characters = expected.split("");
    for (let index = -1; index <= characters.length; ++index)
        cases.push({ string, characters, index });
    cases.push({ string, characters, index: 0x7fffffff });
    cases.push({ string, characters, index: -0x80000000 });
}

const latin1 = "abc\0\x7f\x80\xffhij";
addCase(latin1.slice(0, 3), "abc");
addCase(latin1.slice(2, 8), "c\0\x7f\x80\xffh");
addCase(latin1.slice(7), "hij");
addCase(latin1.slice(1, 9).slice(1, 4), "c\0\x7f");

const utf16 = "abc\xff\u0100\u3042\ud83d\ude00ij";
addCase(utf16.slice(0, 3), "abc");
addCase(utf16.slice(2, 7), "c\xff\u0100\u3042\ud83d");
addCase(utf16.slice(7), "\ude00ij");

// The offset does not fit in 16 bits.
addCase(createNonRopeNonAtomString("-".repeat(0x10001) + "abcd").slice(0x10001, -1), "abc");
addCase(createNonRopeNonAtomString("\u3042".repeat(0x10001) + "abcd").slice(0x10001, -1), "abc");

// Atomizing the base changes its width after the substring is created.
const atoms = { [$vm.make16BitStringIfPossible("KLMNOPQ".toLowerCase())]: 1, rstuvwx: 2 };
{
    const base = "KLMNOPQ".toLowerCase();
    const string = base.slice(2, 6);
    shouldBe(atoms[base], 1);
    shouldBe(is8BitString(string), true);
    shouldBe(is8BitString(base), false);
    addCase(string, "mnop");
}
{
    const base = $vm.make16BitStringIfPossible("rstuvwx");
    const string = base.slice(2, 6);
    shouldBe(atoms[base], 2);
    shouldBe(is8BitString(string), false);
    shouldBe(is8BitString(base), true);
    addCase(string, "tuvw");
}

function concat(a, b) {
    return a + b;
}
noInline(concat);

const alphabet = "abcdefghijklmnopqrstuvwxyz";
const alphabetCharacters = alphabet.split("");

function test(get) {
    for (let i = 0; i < Math.max(testLoopCount, cases.length * 2); ++i) {
        const position = i % alphabet.length;
        shouldBe(get(alphabet, position), alphabetCharacters[position]);
        shouldBe(get(concat(alphabet, latin1), position), alphabetCharacters[position]);

        const { string, characters, index } = cases[i % cases.length];
        shouldBe(get(string, index), characters[index]);
    }
}
noDFG(test);

test(getInBaseline);
for (const { string } of cases)
    shouldBe(isRope(string), true);

// Once this has seen an array, DFG and FTL use the IC instead of resolving the rope.
for (let i = 0; i < testLoopCount; ++i)
    getPolymorphic(alphabetCharacters, 0);
test(getPolymorphic);
