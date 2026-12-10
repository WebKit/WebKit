function test() {
    let count = 0;
    for (let i = 0; i < 2000; ++i)
        count += createGlobalObject().Array.prototype.push.length;
    return count;
}

const result = test();
if (result !== 2000)
    throw new Error("Bad result: " + result);
