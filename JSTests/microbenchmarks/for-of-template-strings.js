function hash(strings)
{
    let result = 0;
    for (const string of strings) {
        for (let i = 0; i < string.length; ++i)
            result = (result * 31 + string.charCodeAt(i)) | 0;
    }
    return result;
}
noInline(hash);

const expected = hash`select * from  where id =  limit 1`;
for (let i = 0; i < 3e5; ++i) {
    const result = hash`select * from ${i} where id = ${i} limit 1`;
    if (result !== expected)
        throw new Error(`bad result: ${result}`);
}
