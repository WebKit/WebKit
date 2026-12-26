const symbols = [Symbol(), Symbol()];

function get(value, key)
{
    return value[key];
}
noInline(get);

let count = 0;
for (let i = 0; i < 1e6; ++i) {
    if (get(i, symbols[i & 1]) === undefined)
        ++count;
}
if (count !== 1e6)
    throw new Error(`bad count: ${count}`);
