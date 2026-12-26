function shouldBe(actual, expected, msg) {
    if (actual !== expected)
        throw new Error("FAIL " + msg + ": got " + actual + ", expected " + expected);
}

// A reviver makes JSON.parse use a parser without templates, so its result is the reference. Every object of a result
// is a distinct object.
function check(actual, expected, label, seen) {
    if (typeof expected !== "object" || expected === null) {
        shouldBe(Object.is(actual, expected), true, label + " is " + String(expected) + ", not " + String(actual));
        return;
    }
    shouldBe(typeof actual === "object" && actual !== null, true, label + " object");
    shouldBe(seen.has(actual), false, label + " distinct");
    seen.add(actual);
    shouldBe(Array.isArray(actual), Array.isArray(expected), label + " array");
    shouldBe(Object.keys(actual).join(), Object.keys(expected).join(), label + " keys");
    for (const key of Object.keys(expected))
        check(actual[key], expected[key], label + "." + key, seen);
}
function parseAndCheck(source, label) {
    check(JSON.parse(source), JSON.parse(source, (key, value) => value), label, new Set());
}

// A place where objects do not repeat stops looking them up and offering them as templates, and tries again from time
// to time. So each place below reads objects that do not repeat, then ones that do, then ones that do not again, and
// mixes of both. Texts are around the lengths that change how a template's text is hashed, with the part that differs
// at its start, in its middle, and at its end.
function unique(i, length) {
    const id = "id" + i;
    switch (i % 3) {
    case 0:
        return { s: id + "x".repeat(Math.max(0, length - id.length)) };
    case 1:
        return { a: "x".repeat(Math.max(0, length >> 1)), id, b: "y".repeat(Math.max(0, length >> 1)) };
    default:
        return { s: "x".repeat(Math.max(0, length - id.length)) + id };
    }
}
const lengths = [8, 24, 25, 26, 40, 57, 58, 120, 240, 249, 250];
const repeated = lengths.map((length, i) => ({ s: "r".repeat(length), n: i }));

function elements(round, phase) {
    const result = [];
    for (let i = 0; i < 120; ++i) {
        const length = lengths[i % lengths.length];
        switch (phase) {
        case 0:
        case 2:
            result.push(unique(round * 100000 + phase * 1000 + i, length));
            break;
        case 1:
            result.push(repeated[i % 3]);
            break;
        default:
            result.push(i % 2 ? repeated[i % repeated.length] : unique(round * 100000 + phase * 1000 + i, length));
            break;
        }
    }
    return result;
}

const rounds = 2 + Math.ceil(testLoopCount / 10000);
for (let round = 0; round < rounds; ++round) {
    const phases = [0, 1, 2, 3, 1].map(phase => elements(round, phase));
    const all = phases.flat();
    const label = "round " + round;
    // Depth 0, as elements of a top-level array.
    parseAndCheck(JSON.stringify(all), label + " top level");
    // Values of a property.
    parseAndCheck(JSON.stringify(all.map(value => ({ kind: "frame", value }))), label + " property values");
    // Elements of an array value, in one array and in many.
    parseAndCheck(JSON.stringify({ list: all }), label + " array value");
    parseAndCheck(JSON.stringify(phases.map(list => ({ list }))), label + " array values");
    // The same, with spaces, so that the lexer reads the separators.
    parseAndCheck(JSON.stringify({ list: all }, null, 1), label + " spaced array value");
    // Objects that are each read in a frame of their own: values after spaces, values of keys that the name tables do
    // not have, such as those of a map from IDs, and the elements of arrays in an array.
    parseAndCheck(JSON.stringify(all.map(value => ({ kind: "frame", value })), null, 1), label + " spaced property values");
    parseAndCheck(JSON.stringify(Object.fromEntries(all.map((value, i) => ["key" + round + "_" + i, value]))), label + " map values");
    parseAndCheck(JSON.stringify(phases.map(list => list.map(value => [value, value]))), label + " arrays in arrays");
    // An array value that starts with an object is read in the frame, and arrays after that object in their own frames.
    parseAndCheck(JSON.stringify({ lists: [{ first: true }, ...phases.map(list => list.map(value => [value]))] }), label + " arrays in an array value");
    // A place keeps its count from one parse to the next, so the second parse starts where the first backed off.
    parseAndCheck(JSON.stringify(phases[0].map(value => ({ kind: "frame", value }))), label + " unique property values");
    parseAndCheck(JSON.stringify(phases[1].map(value => ({ kind: "frame", value }))), label + " repeated property values");
    // Text with a character outside Latin-1 is 16-bit, which has no templates, and reads objects of the same shapes in
    // the same places as the 8-bit text around it.
    const repeatedText = JSON.stringify(phases[1].map(value => ({ kind: "frame", value })));
    parseAndCheck(repeatedText.slice(0, -1) + ',"\u4e00"]', label + " 16-bit");
    parseAndCheck(repeatedText, label + " 8-bit after 16-bit");
    if (round % 2)
        gc();
}
