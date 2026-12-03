function* gen(count) {
    let d0 = 0.5, d1 = 1.5, d2 = 2.5, d3 = 3.5, d4 = 4.5, d5 = 5.5, d6 = 6.5, d7 = 7.5;
    for (let i = 0; i < count; ++i) {
        yield i;
        d0 += 1; d1 += 1; d2 += 1; d3 += 1; d4 += 1; d5 += 1; d6 += 1; d7 += 1;
    }
    return d0 + d1 + d2 + d3 + d4 + d5 + d6 + d7;
}

let result = 0;
for (let i = 0; i < 1e4; ++i) {
    let iterator = gen(20);
    let step;
    while (!(step = iterator.next()).done)
        result += step.value;
    result += step.value;
}
if (result !== 1e4 * (190 + 192))
    throw new Error(`bad result: ${result}`);
