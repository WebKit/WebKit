const source = { a: 1, b: 2, get c() { return 3; }, d: 4, e: 5, f: 6 };

function test(source)
{
    return Object.assign({ }, source);
}
noInline(test);

let result;
for (let i = 0; i < 2e5; ++i)
    result = test(source);
if (result.c !== 3 || result.f !== 6)
    throw new Error("bad result");
