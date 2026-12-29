function shouldBe(a, b, testname) {
    if (a !== b)
        throw new Error(`${testname}: Expected ${b} but got ${a}`);
}

function test(arrayIterator) {
    return Iterator.prototype.toArray.call(arrayIterator);
}

// values()
{
    const source = [1, 2, 3, 4, 5];
    const arr = test(source.values());
    shouldBe(arr.length, 5, "values length");
    shouldBe(arr[0], 1, "values[0]");
    shouldBe(arr[1], 2, "values[1]");
    shouldBe(arr[2], 3, "values[2]");
    shouldBe(arr[3], 4, "values[3]");
    shouldBe(arr[4], 5, "values[4]");
}

// keys()
{
    const source = ["a", "b", "c"];
    const arr = test(source.keys());
    shouldBe(arr.length, 3, "keys length");
    shouldBe(arr[0], 0, "keys[0]");
    shouldBe(arr[1], 1, "keys[1]");
    shouldBe(arr[2], 2, "keys[2]");
}

// entries()
{
    const source = ["a", "b"];
    const arr = test(source.entries());
    shouldBe(arr.length, 2, "entries length");
    shouldBe(arr[0][0], 0, "entries[0][0]");
    shouldBe(arr[0][1], "a", "entries[0][1]");
    shouldBe(arr[1][0], 1, "entries[1][0]");
    shouldBe(arr[1][1], "b", "entries[1][1]");
}

// Partially consumed and exhausted iterator
{
    const source = [1, 2, 3, 4, 5];
    const arrayIter = source.values();
    arrayIter.next();
    const arr = test(arrayIter);
    shouldBe(arr.length, 4, "partially consumed length");
    shouldBe(arr[0], 2, "partially consumed[0]");
    shouldBe(arr[1], 3, "partially consumed[1]");
    shouldBe(arr[2], 4, "partially consumed[2]");
    shouldBe(arr[3], 5, "partially consumed[3]");

    const empty = test(arrayIter);
    shouldBe(empty.length, 0, "exhausted length");
}

// Sparse array with holes
{
    const source = [1, , 3];
    const arr = test(source.values());
    shouldBe(arr.length, 3, "sparse length");
    shouldBe(arr[0], 1, "sparse[0]");
    shouldBe(arr[1], undefined, "sparse[1]");
    shouldBe(arr[2], 3, "sparse[2]");
}

// Non-JSArray iteratedObject (falls back from isJSArray guard)
{
    const arrayLike = { length: 3, 0: 10, 1: 20, 2: 30 };
    const arr = test(Array.prototype.values.call(arrayLike));
    shouldBe(arr.length, 3, "array-like length");
    shouldBe(arr[0], 10, "array-like[0]");
    shouldBe(arr[1], 20, "array-like[1]");
    shouldBe(arr[2], 30, "array-like[2]");

    const typed = new Int32Array([4, 5, 6]);
    const typedArr = test(typed.values());
    shouldBe(typedArr.length, 3, "typed array length");
    shouldBe(typedArr[0], 4, "typed array[0]");
    shouldBe(typedArr[1], 5, "typed array[1]");
    shouldBe(typedArr[2], 6, "typed array[2]");
}

// Getter that mutates the array during toArray()
{
    const source = [1, 2, 3];
    Object.defineProperty(source, 1, {
        get() {
            source.push(4);
            return 20;
        }
    });
    const arr = test(source.values());
    shouldBe(arr.length, 4, "mutating getter length");
    shouldBe(arr[0], 1, "mutating getter[0]");
    shouldBe(arr[1], 20, "mutating getter[1]");
    shouldBe(arr[2], 3, "mutating getter[2]");
    shouldBe(arr[3], 4, "mutating getter[3]");
}
