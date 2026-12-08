function test(string) {
    return string.match(/\n/g);
}
noInline(test);

const strings = ["a", "  ", "abcdefg", ": wxyz;"];
let count = 0;
for (let i = 0; i < 2e6; ++i) {
    if (test(strings[i & 3]) === null)
        ++count;
}
if (count !== 2e6)
    throw new Error("bad result: " + count);
