function test(iter) {
    let sum = 0;
    Iterator.prototype.forEach.call(iter, function(value) {
        sum += value;
    });
    return sum;
}

const array = [];
for (let i = 0; i < 12; ++i) {
    array.push(i * 2);
}

let r;
for (let i = 0; i < testLoopCount; ++i) {
    r = test(array.values());
}
