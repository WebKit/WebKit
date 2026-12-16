// Backtracking into a long alternation resumes at the alternative after the one that matched. Alternations this long
// store hundreds of backtracking return addresses, which are all filled in when the compiled code is linked.

const words = [];
for (let i = 0; i < 400; ++i) {
    let word = "";
    for (let n = i; ; n = Math.floor(n / 7) - 1) {
        word += String.fromCharCode(97 + (n % 7));
        if (n < 7)
            break;
    }
    words.push(word);
}
// Shorter words first, so most inputs match a prefix of themselves before the right alternative.
words.sort((a, b) => a.length - b.length || (a < b ? -1 : 1));
const set = new Set(words);
const keyword = new RegExp("\\b(?:" + words.join("|") + ")\\b", "g");
const captured = new RegExp("(^|\\s)(" + words.join("|") + ")(?=\\s|$)");

// Each word is a proper prefix of word + "a", so every alternative matches and is then backtracked out of.
const probes = [];
for (const word of words)
    probes.push(word, word + "a");

function check(text, expected) {
    if (text !== expected)
        throw new Error("Expected " + JSON.stringify(expected) + " but got " + JSON.stringify(text));
}

for (const probe of probes) {
    for (const subject of [probe, (probe + "\u0100").slice(0, -1), "\u0100 " + probe]) {
        const plain = subject.replace("\u0100 ", "");
        const inSet = set.has(plain);

        keyword.lastIndex = 0;
        const match = keyword.exec(subject);
        check(match ? match[0] : null, inSet ? plain : null);

        const captureMatch = captured.exec(subject);
        check(captureMatch ? captureMatch[2] : null, inSet ? plain : null);
    }
}
