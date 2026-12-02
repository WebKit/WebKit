function test(date)
{
    return date.toUTCString();
}
noInline(test);

var dates = [];
for (var i = 0; i < 1000; ++i)
    dates.push(new Date(1731800000000 + i * 12345));
var result;
for (var i = 0; i < 1e6; ++i)
    result = test(dates[i % 1000]);
if (result !== "Sun, 17 Nov 2024 02:58:52 GMT")
    throw new Error("bad result: " + result);
