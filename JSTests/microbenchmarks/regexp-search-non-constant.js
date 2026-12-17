function Tokenizer(source) {
    this.digit = new RegExp("[0-9]");
    this.source = source;
}

Tokenizer.prototype.countWordsWithDigits = function () {
    let count = 0;
    let start = 0;
    const source = this.source;
    for (let i = 0; i <= source.length; ++i) {
        if (i === source.length || source.charCodeAt(i) === 0x20) {
            if (source.slice(start, i).search(this.digit) !== -1)
                ++count;
            start = i + 1;
        }
    }
    return count;
};

const source = "let x1 = y + 42 ; for ( const item2 of list ) total += item2 . weight * 3 ; return v8 ? a : b9 ;";
let total = 0;
for (let i = 0; i < 20000; ++i)
    total += new Tokenizer(source).countWordsWithDigits();
if (total !== 20000 * 7)
    throw new Error("bad total " + total);
