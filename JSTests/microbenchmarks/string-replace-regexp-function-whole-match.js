function test(string, regExp, func) {
    return string.replace(regExp, func);
}
noInline(test);

const strings = [];
for (let i = 0; i < 64; ++i)
    strings.push("v" + i + ".2.3");

const regExp = /^v(\d+)\.(\d+)\.(\d+)$/;
const func = (match, major, minor, patch) => major + "." + minor + ".0";

let length = 0;
for (let i = 0; i < 4e5; ++i)
    length += test(strings[i & 63], regExp, func).length;

if (length !== 2337500)
    throw new Error("bad result: " + length);
