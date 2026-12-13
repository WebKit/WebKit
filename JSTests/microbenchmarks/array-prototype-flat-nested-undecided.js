let array = [
    ["a", "b", "c"],
    [],
    ["d", "e", "f"],
    ["g", "h"],
];

function test(array) {
    return array.flat();
}
noInline(test);

let result;
for (let i = 0; i < 3e5; ++i)
    result = test(array);

if (result.join() !== "a,b,c,d,e,f,g,h")
    throw new Error("bad result: " + result);
