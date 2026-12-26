function sum(array)
{
    let result = 0;
    for (const value of array)
        result += value;
    return result;
}
noInline(sum);

const array = Object.seal([1, 2, 3, 4, 5, 6, 7, 8]);
for (let i = 0; i < 3e5; ++i) {
    const result = sum(array);
    if (result !== 36)
        throw new Error(`bad result: ${result}`);
}
