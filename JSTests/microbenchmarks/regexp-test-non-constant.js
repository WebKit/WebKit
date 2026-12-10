function Parser(source) {
    this.keywords = new RegExp("^(?:break|case|catch|continue|debugger|default|do|else|finally|for|function|if|return|switch|throw|try|var|const|while|with|new|this|super|class|extends|export|import|null|true|false|in|instanceof|typeof|void|delete)$");
    this.source = source;
}

Parser.prototype.countKeywords = function () {
    let count = 0;
    let start = 0;
    const source = this.source;
    for (let i = 0; i <= source.length; ++i) {
        if (i === source.length || source.charCodeAt(i) === 0x20) {
            if (this.keywords.test(source.slice(start, i)))
                ++count;
            start = i + 1;
        }
    }
    return count;
};

const source = "function foo ( bar , baz ) { if ( bar instanceof Baz ) return this . value ; else for ( const item of list ) total += item . weight ; while ( running ) step ( ) ; }";
let total = 0;
for (let i = 0; i < 20000; ++i)
    total += new Parser(source).countKeywords();
if (total !== 20000 * 9)
    throw new Error("bad total " + total);
