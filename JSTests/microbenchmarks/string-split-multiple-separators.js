// Splits the same atom subject by several separators.

function test(string)
{
    return string.split(",").length + string.split(";").length + string.split("|").length;
}
noInline(test);

var string = "alpha,bravo;charlie|delta";
var result = 0;
for (var i = 0; i < 1e5; ++i)
    result += test(string);

if (result !== 6e5)
    throw new Error("bad result: " + result);
