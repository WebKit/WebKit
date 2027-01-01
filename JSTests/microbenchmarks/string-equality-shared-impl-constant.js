// The non-atom string keeps the comparison from being speculated as StringIdentUse.
let types = [["text", "plain"].join("/")];
for (let i = 0; i < 15; ++i)
    types.push("application/x-www-form-urlencoded");

function count(types) {
    let result = 0;
    for (let i = 0; i < types.length; ++i) {
        if (types[i] === "application/x-www-form-urlencoded")
            result++;
    }
    return result;
}
noInline(count);

let result = 0;
for (let i = 0; i < 3e5; ++i)
    result += count(types);
if (result !== 15 * 3e5)
    throw new Error("Bad result: " + result);
