function countHandlers(keys) {
    let count = 0;
    for (let i = 0; i < keys.length; ++i) {
        if (/^on[A-Z]/.test(keys[i]))
            count++;
    }
    return count;
}
noInline(countHandlers);

const keys = ["onClick", "class", "value", "style", "onInput", "id", "online", "href"];
let count = 0;
for (let i = 0; i < 1e6; ++i)
    count += countHandlers(keys);
if (count !== 2e6)
    throw new Error("bad count: " + count);
