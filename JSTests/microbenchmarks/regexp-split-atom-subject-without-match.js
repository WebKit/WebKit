// Property names are atoms. There are more of them than entries in the split cache.
const keys = [];
for (let i = 0; i < 1000; ++i)
    keys.push(Object.keys({ ["someRatherLongPropertyNameForTheConfiguration" + i]: i })[0]);

function split(string) {
    return string.split(/[.\[\]]/);
}
noInline(split);

let count = 0;
for (let i = 0; i < 3e5; ++i)
    count += split(keys[i % 1000]).length;

if (count !== 3e5)
    throw new Error("bad count: " + count);
