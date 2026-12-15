function shouldBe(actual, expected, message) {
    if (!Object.is(actual, expected))
        throw new Error(message + ": bad value " + actual + ", expected " + expected);
}

function int52Sum(b, q, n) {
    var d = 0;
    for (var c = 0; c < 64; ++c) {
        d = 16 > c ? b[c & 15] : (b[(c + 1) & 15] >>> 7 ^ b[(c + 14) & 15] << 3) + b[c & 15] | 0;
        d = d + q + (n >>> 6 ^ n << 26) + (q & n) + c;
        n = n + d | 0;
        q = d + (q ^ n) | 0;
    }
    return [d, n, q];
}
noInline(int52Sum);

function int52SumReference(b, q, n) {
    var d = 0;
    for (var c = 0; c < 64; ++c) {
        d = 16 > c ? b[c & 15] : (b[(c + 1) & 15] >>> 7 ^ b[(c + 14) & 15] << 3) + b[c & 15] | 0;
        d = d + q + (n >>> 6 ^ n << 26) + (q & n) + c;
        n = n + d | 0;
        q = d + (q ^ n) | 0;
    }
    return [d, n, q];
}
noDFG(int52SumReference);
noFTL(int52SumReference);

function makeDoubleArray(values) {
    var a = [0.5];
    a.length = 0;
    for (var i = 0; i < values.length; ++i)
        a.push(values[i]);
    return a;
}

var doubleArrayIndexingMode = $vm.indexingMode(makeDoubleArray([0.5]));

function makeBlock(kind, seed) {
    var words = [];
    for (var i = 0; i < 16; ++i)
        words.push(((seed + i) * 0x9e3779b1) | 0);
    if (kind === "double") {
        var a = makeDoubleArray(words);
        a[8] = 0x10000000000 - 0x80000000;
        return a;
    }
    if (kind === "uint32")
        return new Uint32Array(words);
    return words;
}

function check(a, b, q, n, message) {
    var r = int52Sum(a, q, n);
    var e = int52SumReference(b, q, n);
    for (var j = 0; j < 3; ++j)
        shouldBe(r[j], e[j], message + " " + j);
}

var kinds = ["int32", "double", "uint32"];
for (var i = 0; i < testLoopCount; ++i) {
    var kind = kinds[i % kinds.length];
    check(makeBlock(kind, i), makeBlock(kind, i), i | 0, (i * 13) | 0, "int52Sum " + kind + " " + i);
}

var oddWords = [0.5, -0, 2 ** 52, -(2 ** 53), Infinity, 2 ** 51 - 1, -(2 ** 51), 2 ** 51, 1e300, -1.5, 3, 4, 5, 6, 7, 8];
shouldBe($vm.indexingMode(makeDoubleArray(oddWords)), doubleArrayIndexingMode, "indexing mode of odd words");
for (var i = 0; i < testLoopCount / 50; ++i)
    check(makeDoubleArray(oddWords), makeDoubleArray(oddWords), i, i * 3, "odd words " + i);
for (var i = 0; i < testLoopCount / 10; ++i) {
    var kind = kinds[i % kinds.length];
    check(makeBlock(kind, i), makeBlock(kind, i), i | 0, (i * 13) | 0, "int52Sum after odd words " + kind + " " + i);
}

var warmBlocks = [makeBlock("int32", 1), makeBlock("double", 2), makeBlock("uint32", 3)];

function makeWarmLoader(body, name) {
    // Loaders with identical source text would share profiling data, so give each one its own text.
    var loader = new Function("a", "i", body + " // " + name);
    noInline(loader);
    for (var k = 0; k < testLoopCount / 10; ++k)
        loader(warmBlocks[k % warmBlocks.length], k & 15);
    return loader;
}

function wordsStartingWith(value, message) {
    var words = makeDoubleArray([value, 1, 2, 3]);
    shouldBe($vm.indexingMode(words), doubleArrayIndexingMode, "indexing mode of " + message);
    return words;
}

var specialWords = [-0, 0.5, -1.5, 2 ** 51 - 1, -(2 ** 51), 2 ** 51, -(2 ** 51) - 1, 2 ** 52, -(2 ** 53), 1e300, Infinity, -Infinity];
for (var i = 0; i < specialWords.length; ++i) {
    var message = "special word " + i;
    var loadWord = makeWarmLoader("return a[i];", message);
    shouldBe(loadWord(wordsStartingWith(specialWords[i], message), 0), specialWords[i], message);
}

var loadHole = makeWarmLoader("return a[i];", "hole");
var holey = makeDoubleArray([1, 2, 3, 4]);
delete holey[0];
shouldBe($vm.indexingMode(holey), doubleArrayIndexingMode, "indexing mode of holey");
shouldBe(loadHole(holey, 0), undefined, "hole");

var loadTruncated = makeWarmLoader("return a[i] | 0;", "truncated");
shouldBe(loadTruncated(wordsStartingWith(-0, "truncated -0"), 0), 0, "-0 | 0");

var loadTwice = makeWarmLoader("var x = a[i] + 1; return [x, 1 / a[i]];", "twice");
var twice = loadTwice(wordsStartingWith(-0, "twice -0"), 0);
shouldBe(twice[0], 1, "-0 + 1");
shouldBe(twice[1], -Infinity, "1 / -0");
