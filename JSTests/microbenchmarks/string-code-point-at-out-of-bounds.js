function test(string, position) {
    return string.codePointAt(position);
}
noInline(test);

const string = "lorem ipsum dolor sit amet";
for (let i = 0; i < 4e6; ++i) {
    const result = test(string, string.length);
    if (result !== undefined)
        throw new Error(`bad value: ${result}`);
}
