//@ requireOptions("--useRegExpJIT=false")
//@ skip if $model == "Apple Watch Series 3"
// Exercises the Yarr bytecode interpreter: simple terms, alternatives, captures,
// lookaround, backreferences, greedy backtracking, and unicode character classes.

function makeText(n) {
    let words = ["alpha", "beta", "gamma", "delta@example.com", "1234-5678", "foo_bar", "Hello World", "x=42;", "<tag attr=\"v\">", "\t\n"];
    let s = "";
    for (let i = 0; i < n; ++i)
        s += words[(i * 7) % words.length] + " ";
    return s;
}

const text = makeText(4000);
const prose = "The quick brown fox jumps over the lazy dog. 2024-01-15T10:20:30Z user@mail.example.org ".repeat(200);
const kana = "\u3042\u3044\u3046abc\u{1F600}def".repeat(300);

const tests = [
    [/[a-z]+@[a-z]+\.[a-z]{2,}/g, text],
    [/(\d+)-(\d+)/g, text],
    [/\b(alpha|beta|gamma|delta)\b/g, text],
    [/<(\w+)\s+(\w+)="([^"]*)">/g, text],
    [/(?:foo|bar)_(?:foo|bar)/g, text],
    [/H.*?d/g, text],
    [/x=(\d+);/g, text],
    [/[A-Z][a-z]+\s[A-Z][a-z]+/g, text],
    [/(a|b)*c/g, text],
    [/\s+/g, text],
    [/(a+)+b/, "aaaaaaaaaaaaaaaaaaaaaaaaab".repeat(20)],
    [/(a|aa)*b/, "aaaaaaaaaaaaaaaaaaaaaaaaab".repeat(20)],
    [/^(?:(\w+)\s?)*$/, "word ".repeat(200)],
    [/(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})Z/g, prose],
    [/([\w.]+)@([\w.]+)\.(\w+)/g, prose],
    [/(?<=over )the/g, prose],
    [/\b\w+(?=\.)/g, prose],
    [/(quick|lazy) (\w+)/gi, prose],
    [/[\u3040-\u309f]+/gu, kana],
    [/\p{L}+/gu, kana],
    [/(\w)\1/g, prose],
];

let count = 0;
for (let iteration = 0; iteration < 20; ++iteration) {
    for (const [regExp, string] of tests) {
        if (regExp.global) {
            regExp.lastIndex = 0;
            while (regExp.exec(string))
                ++count;
        } else if (regExp.exec(string))
            ++count;
    }
}

if (count !== 228080)
    throw new Error("Bad count: " + count);
