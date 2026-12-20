function countCommas(string) {
    var count = 0;
    for (var i = 0, length = string.length; i < length; ++i) {
        if (string[i] === ",")
            count++;
    }
    return count;
}
noInline(countCommas);
// DFG would resolve the ropes instead of using the IC.
noDFG(countCommas);

var lines = ("name,age,city,country,".repeat(3) + "\n").repeat(4).split("\n");

for (var i = 0; i < 1e5; ++i) {
    if (countCommas(lines[i & 3]) !== 12)
        throw new Error("bad value");
}
