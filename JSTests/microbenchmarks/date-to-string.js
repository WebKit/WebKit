function test(date)
{
    return date.toString();
}
noInline(test);

var dates = [];
for (var i = 0; i < 1000; ++i)
    dates.push(new Date(1731800000000 + i * 12345));
var result;
for (var i = 0; i < 5e5; ++i)
    result = test(dates[i % 1000]);
if (Date.parse(result) !== 1731812332000)
    throw new Error("bad result: " + result);
