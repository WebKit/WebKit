function test(date)
{
    return date.toISOString();
}
noInline(test);

var dates = [];
for (var i = 0; i < 1000; ++i)
    dates.push(new Date(1731800000000 + i * 12345));
var result;
for (var i = 0; i < 1e6; ++i)
    result = test(dates[i % 1000]);
if (result !== "2024-11-17T02:58:52.655Z")
    throw new Error("bad result: " + result);
