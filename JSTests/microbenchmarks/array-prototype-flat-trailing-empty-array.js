function makeEmpty() {
    let array = ["x"];
    array.pop();
    return array;
}

// The result has exactly as many elements as its storage can have.
let array = [
    ["a", "b", "c"],
    ["d", "e", "f"],
    ["g", "h", "i"],
    makeEmpty(),
];

function test(array) {
    return array.flat();
}
noInline(test);

let result;
for (let i = 0; i < 1e5; ++i)
    result = test(array);

if (result.join() !== "a,b,c,d,e,f,g,h,i")
    throw new Error("bad result: " + result);
