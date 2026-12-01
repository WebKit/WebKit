function test(object)
{
    return JSON.stringify(object);
}
noInline(test);

var array = [];
for (var i = 0; i < 1000; ++i)
    array.push({ id: i, createdAt: new Date(1731800000000 + i * 12345) });
var result;
for (var i = 0; i < 300; ++i)
    result = test(array);
var expected = '{"id":999,"createdAt":"2024-11-17T02:58:52.655Z"}]';
if (!result.endsWith(expected))
    throw new Error("bad result: " + result.slice(-expected.length));
