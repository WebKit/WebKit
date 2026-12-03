// The result has exactly as many elements as its storage can have.
let array = [];
for (let i = 0; i < 32; ++i)
    array.push(i);
delete array[31];

function test(array) {
    return array.flat();
}
noInline(test);

let result;
for (let i = 0; i < 1e5; ++i)
    result = test(array);

if (result.join() !== array.slice(0, 31).join())
    throw new Error("bad result: " + result);
