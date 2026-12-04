function split(string, separator)
{
    return string.split(separator).length;
}
noInline(split);

const subjects = [];
for (let i = 0; i < 64; ++i)
    subjects.push(["-abcdef-ghijklmn-", "ab-cd-ef-", "x-y-z-w-v-"][i % 3] + i);

let count = 0;
for (let i = 0; i < 1e6; ++i)
    count += split(subjects[i & 63], "-");
if (count !== 4656250)
    throw new Error("bad count: " + count);
