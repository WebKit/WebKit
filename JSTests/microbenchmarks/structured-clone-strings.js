function makeValue()
{
    let array = [];
    for (let i = 0; i < 200; ++i) {
        array.push({
            id: i,
            name: "item-name-" + (i % 20) + "-with-a-reasonably-long-suffix-to-make-copying-visible",
            description: "This is a long description string that is shared by many objects ".repeat(100) + (i % 5),
            tags: ["alpha", "beta", "gamma", "delta-" + (i % 7)],
            wide: "\u3042\u3044\u3046\u3048\u304a".repeat(400) + (i % 3),
        });
    }
    return array;
}

let value = makeValue();
let result;
for (let i = 0; i < 1000; ++i)
    result = structuredClone(value);

if (result.length !== value.length || result[199].name !== value[199].name || result[7].wide !== value[7].wide || result[3].tags[3] !== value[3].tags[3])
    throw new Error("bad clone");
