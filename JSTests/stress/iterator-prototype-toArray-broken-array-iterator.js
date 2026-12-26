function shouldBe(a, b, testname) {
    if (a !== b)
        throw new Error(`${testname}: Expected ${b} but got ${a}`);
}

function test(arrayIter) {
    return Iterator.prototype.toArray.call(arrayIter);
}

// Own "next" property on JSArrayIterator
{
    const array = [1, 2, 3, 4, 5];
    const arrayIterator = array.values();
    let count = 0;
    arrayIterator.next = () => {
        if (count++ > 2)
            return { value: 1, done: true };
        return { value: 1, done: false };
    };
    const arr = test(arrayIterator);
    shouldBe(arr.length, 3, "own next length");
    shouldBe(arr[0], 1, "own next[0]");
    shouldBe(arr[1], 1, "own next[1]");
    shouldBe(arr[2], 1, "own next[2]");
}

// Custom prototype on JSArrayIterator
{
    const array = [1, 2, 3, 4, 5];
    const arrayIterator = array.values();
    const customProto = Object.create(Object.getPrototypeOf(arrayIterator));
    let count = 0;
    customProto.next = () => {
        if (count++ > 1)
            return { value: undefined, done: true };
        return { value: 42, done: false };
    };
    Object.setPrototypeOf(arrayIterator, customProto);
    const arr = test(arrayIterator);
    shouldBe(arr.length, 2, "custom proto length");
    shouldBe(arr[0], 42, "custom proto[0]");
    shouldBe(arr[1], 42, "custom proto[1]");
}

// Modified %ArrayIteratorPrototype%.next (breaks the watchpoint)
{
    const array = [1, 2, 3, 4, 5];
    const arrayIteratorPrototype = Object.getPrototypeOf([].values());
    let count = 0;
    arrayIteratorPrototype.next = () => {
        if (count++ > 2)
            return { value: 1, done: true };
        return { value: 1, done: false };
    };
    const arr = test(array.values());
    shouldBe(arr.length, 3, "broken prototype next length");
    shouldBe(arr[0], 1, "broken prototype next[0]");
    shouldBe(arr[1], 1, "broken prototype next[1]");
    shouldBe(arr[2], 1, "broken prototype next[2]");
}
