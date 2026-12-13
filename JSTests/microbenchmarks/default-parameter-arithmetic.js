function pageCount(total, perPage = 20) { return Math.ceil(total / perPage); }
function offsetFor(page, perPage = 20) { return (page - 1) * perPage; }
function remaining(total, used = 5) { return total - used; }
function column(index, columns = 4) { return index % columns; }
function withDiscount(price, rate = 0.1) { return price - price * rate; }

const totals = [];
for (let i = 0; i < 16; ++i)
    totals.push(100 + i * 37);

function test(i) {
    let result = 0;
    for (let j = 0; j < 8; ++j) {
        let total = totals[(i + j) & 15];
        result += pageCount(total) + offsetFor(j + 1) + remaining(total) + column(total) + withDiscount(total);
    }
    // Call sites mix calls with and without the optional argument.
    if (!(i & 63))
        result += pageCount(i, 50) + offsetFor(2, 10) + remaining(i, 3) + column(i, 7) + withDiscount(i, 0.25);
    return result;
}
noInline(test);

let result = 0;
for (let i = 0; i < 2e5; ++i)
    result = (result + test(i)) | 0;
if (result !== 1837793244)
    throw new Error("Bad result: " + result);
