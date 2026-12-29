function test(iter) {
    return Iterator.prototype.toArray.call(iter);
}

const array = [];
for (let i = 0; i < 12; ++i) {
    array.push(i * 2)
}

let r;
for (let i = 0; i < testLoopCount; ++i) {
    r = test(array.values());
}
