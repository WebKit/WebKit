function sortByScore(items) {
    return items.slice().sort((a, b) => b.score - a.score);
}
noInline(sortByScore);

const items = [];
for (let i = 0; i < 8; ++i)
    items.push({ score: ((i * 5) % 8) * 1.25 + 0.1 });

let result;
for (let i = 0; i < 2e5; ++i)
    result = sortByScore(items);

for (let i = 0; i < 8; ++i) {
    if (result[i].score !== (7 - i) * 1.25 + 0.1)
        throw new Error("bad result at " + i + ": " + result[i].score);
}
