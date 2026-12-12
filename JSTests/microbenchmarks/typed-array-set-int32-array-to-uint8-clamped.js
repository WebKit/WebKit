function test(typedArray, array) {
    typedArray.set(array);
}
noInline(test);

let array = [];
for (let i = 0; i < 1000; ++i)
    array.push(i);

let typedArray = new Uint8ClampedArray(array.length);
for (let i = 0; i < 5e4; ++i)
    test(typedArray, array);
