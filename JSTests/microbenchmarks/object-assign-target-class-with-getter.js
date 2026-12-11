class Node {
    constructor(attributes)
    {
        Object.assign(this, attributes);
    }

    get description() { return this.type + ":" + this.name; }
}

const sources = [];
for (let i = 0; i < 8; ++i)
    sources.push({ type: "type", name: "name" + i, start: i, end: i + 1 });

function test(source)
{
    return new Node(source);
}
noInline(test);

let result;
for (let i = 0; i < 3e5; ++i)
    result = test(sources[i & 7]);
if (result.description !== "type:name7")
    throw new Error("bad result: " + result.description);
