function makeString(index) {
    return ["a".repeat(63), index].join("");
}

function makeAtomString(index) {
    let string = makeString(index);
    ({ })[string] = true;
    return string;
}

// The non-atom string keeps the comparison from being speculated as StringIdentUse.
let strings = [makeString(1)];
for (let i = 0; i < 15; ++i)
    strings.push(makeAtomString(0));
let target = makeAtomString(0);

function count(strings, target) {
    let result = 0;
    for (let i = 0; i < strings.length; ++i) {
        if (strings[i] === target)
            result++;
    }
    return result;
}
noInline(count);

let result = 0;
for (let i = 0; i < 3e5; ++i)
    result += count(strings, target);
if (result !== 15 * 3e5)
    throw new Error("Bad result: " + result);
