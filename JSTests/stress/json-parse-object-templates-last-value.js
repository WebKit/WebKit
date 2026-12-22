function shouldBe(actual, expected, msg) {
    if (actual !== expected)
        throw new Error("FAIL " + msg + ": got " + actual + ", expected " + expected);
}

// A reviver makes JSON.parse use a parser without templates, so its result is the reference. Every object of a result
// is a distinct object, also from the objects of other results.
const seen = new Set();
function check(actual, expected, label) {
    if (typeof expected !== "object" || expected === null) {
        shouldBe(Object.is(actual, expected), true, label + " is " + String(expected) + ", not " + String(actual));
        return;
    }
    shouldBe(typeof actual === "object" && actual !== null, true, label + " object");
    shouldBe(seen.has(actual), false, label + " distinct");
    seen.add(actual);
    shouldBe(Array.isArray(actual), Array.isArray(expected), label + " array");
    shouldBe(Object.getPrototypeOf(actual), Object.getPrototypeOf(expected), label + " prototype");
    shouldBe(Object.keys(actual).join(), Object.keys(expected).join(), label + " keys");
    for (const key of Object.keys(expected))
        check(actual[key], expected[key], label + "." + key);
}
function parseAndCheck(source, label) {
    const result = JSON.parse(source);
    check(result, JSON.parse(source, (key, value) => value), label);
    return result;
}

// Values that the lexer reads rather than parseRecursively's loop, so that an object ending with one ends after the
// lexer has read its "}": literals, negative numbers, numbers followed by a space, strings with escapes, a string that
// is new to the parse, and objects and arrays that a call reads. Some of them cannot be part of a template.
const lastValues = ["true", "false", "null", "-1", "-2147483648", "7 ", '"a\\"b"', '"\\u00e9t\\u00e9"', '"new string"', "-0", "1e300", "-2.5", "{}", "[]", "[ ]", ' {"x":1}', ' {"x":-1}', "[1]", "[{}]", ' {"x":{}}'];
const url = "https://example.com/resources/benchmark-runner.js";

function sources(value) {
    const frame = '{"functionName":"handleEvent","url":"' + url + '","lineNumber":12,"flag":' + value + "}";
    const short = '{"a":' + value + "}";
    return [
        // Depth 0, with and without spaces between elements.
        "[" + [frame, frame, frame, frame].join(",") + "]",
        "[" + [frame, frame, frame].join(" , ") + "]",
        "[" + [short, short, short, short].join(",") + ',"padding to read past the last element"]',
        // Values of properties, last and not last, which end the objects that hold them.
        '{"a":' + frame + ',"b":' + frame + ',"c":' + frame + "}",
        "[" + Array(4).fill('{"id":1,"frame":' + frame + "}").join(",") + "]",
        "[" + Array(4).fill('{"frame":' + frame + ',"id":1}').join(",") + "]",
        "[" + Array(4).fill('{"outer":{"frame":' + frame + "}}").join(",") + "]",
        // Elements of array values, with and without spaces between them, and the objects holding the arrays.
        '{"list":[' + [frame, frame, frame, frame].join(",") + "]}",
        '{"list":[' + [frame, frame, frame].join(", ") + "]}",
        "[" + Array(4).fill('{"list":[' + short + "," + short + '],"id":2}').join(",") + "]",
        // A space before the "}".
        "[" + Array(4).fill('{"a":1,"b":' + value + " }").join(",") + "]",
    ];
}

// The first round records templates, the second uses them, and the third parses after a GC.
const rounds = 2 + Math.ceil(testLoopCount / 10000);
for (let round = 0; round < rounds; ++round) {
    for (const value of lastValues) {
        for (const [index, source] of sources(value).entries()) {
            const label = "round " + round + " value " + value + " source " + index;
            const first = parseAndCheck(source, label);
            // Changing one result does not change the next.
            const stack = [first];
            while (stack.length) {
                const object = stack.pop();
                for (const key of Object.keys(object)) {
                    if (typeof object[key] === "object" && object[key] !== null)
                        stack.push(object[key]);
                }
                if (Array.isArray(object))
                    object.push("changed");
                else
                    object.changed = true;
            }
            parseAndCheck(source, label + " again");
        }
    }
    seen.clear();
    if (round % 2)
        gc();
}

// Errors right after a value that the lexer reads, after objects like it have been made from templates.
const frame = '{"functionName":"handleEvent","url":"' + url + '","lineNumber":12,"flag":true}';
for (const [source, message] of [
    ["[" + frame + "," + frame + "," + frame.slice(0, -1) + " x]", "JSON Parse error: Expected '}'"],
    ["[" + frame + "," + frame + "," + frame.slice(0, -1) + "]", "JSON Parse error: Expected '}'"],
    ["[" + frame + "," + frame + "," + frame.slice(0, -1), "JSON Parse error: Expected '}'"],
    ['{"a":' + frame + ',"b":' + frame + ',"c":' + frame.slice(0, -1) + " ,}", "JSON Parse error: Property name must be a string literal"],
    ['{"list":[' + frame + "," + frame + "," + frame.slice(0, -1) + "]}", "JSON Parse error: Expected '}'"],
    ["[" + frame + "," + frame + "," + frame + "x]", "JSON Parse error: Expected ']'"],
]) {
    for (let i = 0; i < 3; ++i) {
        let error = null;
        try {
            JSON.parse(source);
        } catch (e) {
            error = e;
        }
        shouldBe(error instanceof SyntaxError, true, "throws for " + source);
        shouldBe(error.message, message, "message for " + source);
    }
}
