function sum(string) {
    let result = 0;
    for (let position = 0.5; position < string.length; ++position)
        result += string.codePointAt(position);
    return result;
}
noInline(sum);

const string = "lorem ipsum dolor sit amet ".repeat(40);
let expected = 0;
for (let i = 0; i < string.length; ++i)
    expected += string.charCodeAt(i);

for (let i = 0; i < 4000; ++i) {
    const result = sum(string);
    if (result !== expected)
        throw new Error(`bad value: ${result}, expected ${expected}`);
}
