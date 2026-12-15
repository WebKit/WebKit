// IIFEs are syntax-checked like other functions when an enclosing function is not being compiled.
// Recognizing them as IIFEs must not use more stack, so they nest as deeply as other functions.

function source(operator, depth) {
    return "function enclosing() { return "
        + (operator + "function () { return ").repeat(depth) + "0" + "; }()".repeat(depth) + "; }";
}

function parses(operator, depth) {
    try {
        eval(source(operator, depth));
        return true;
    } catch {
        return false;
    }
}

// `~function` is not recognized as an IIFE.
var low = 1;
var high = 2;
while (parses("~", high)) {
    low = high;
    high *= 2;
}
while (high - low > 1) {
    var middle = (low + high) >> 1;
    if (parses("~", middle))
        low = middle;
    else
        high = middle;
}

// `!function` is.
var depth = Math.floor(low * 0.98);
if (!parses("!", depth))
    throw new Error(`IIFEs do not nest to depth ${depth}, other functions nest to ${low}`);
