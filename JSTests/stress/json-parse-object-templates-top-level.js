function shouldBe(actual, expected, msg) {
    if (actual !== expected)
        throw new Error("FAIL " + msg + ": got " + actual + ", expected " + expected);
}

function shouldThrow(text, message) {
    let error = null;
    try {
        JSON.parse(text);
    } catch (e) {
        error = e;
    }
    shouldBe(error instanceof SyntaxError, true, "throws for " + text);
    shouldBe(error.message, message, "message for " + text);
}

function checkDistinct(value, seen, label) {
    if (!value || typeof value !== "object")
        return;
    shouldBe(seen.has(value), false, label + ": objects are not shared");
    seen.add(value);
    for (const key of Object.keys(value))
        checkDistinct(value[key], seen, label);
}

// None of the strings below has a space, so removing the spaces from a text gives what JSON.stringify writes.
function check(text, label) {
    const parsed = JSON.parse(text);
    shouldBe(JSON.stringify(parsed), text.replace(/\s/g, ""), label);
    checkDistinct(parsed, new Set(), label);
}

// Repeated objects in each place where JSON.parse can make them from templates: elements of a top-level array and of
// arrays in an array, the top-level object, and elements separated by spaces or by values of other kinds. Some share
// their first characters and differ only later, and some cannot be templates.
const pool = [];
for (let i = 0; i < 12; ++i)
    pool.push({ functionName: "handleEvent", url: "https://example.com/app.js", lineNumber: i, columnNumber: 7 * i });
pool.push({ functionName: "f", url: "u", location: { line: 1, column: 2 }, scopes: [] });
pool.push({ type: "click", detail: 1 });
pool.push({ type: "measure", time: 1.5 });
pool.push({ a: { b: 1 }, c: [], d: { e: 2 } });
pool.push({ a: 1, b: 2, c: 3, d: 4, e: 5, f: 6, g: 7 });

const rounds = Math.ceil(testLoopCount / 2500);
for (let round = 0; round < rounds; ++round) {
    const elements = [];
    for (let i = 0; i < 300; ++i)
        elements.push(JSON.stringify(pool[(i * 7 + round) % pool.length]));
    const compact = "[" + elements.join(",") + "]";
    check(compact, "top-level array " + round);
    check("[" + compact + "," + compact + "]", "arrays in an array " + round);
    check("[" + elements.join(", ") + "]", "spaced top-level array " + round);
    check('{"items":' + compact + "}", "array value " + round);
    check("[" + elements.map(e => '{"items":[' + e + ", " + e + ",null," + e + ",[" + e + "]," + e + "]}").join(",") + "]", "spaced and mixed array values " + round);
    for (const element of elements.slice(0, 20))
        check(element, "top-level object " + round);
}

// A GC clears the templates recorded before it, and frees the table after a GC with nothing recorded since the previous one.
{
    const once = pool.map(object => JSON.stringify(object)).join(",");
    const text = "[" + once + "," + once + "]";
    check(text, "before a GC");
    gc();
    check(text, "after a GC");
    gc();
    gc();
    check(text, "after the table is freed");
}

const frame = JSON.stringify(pool[0]);
shouldThrow("[" + frame + "," + frame + "," + frame, "JSON Parse error: Expected ']'");
shouldThrow("[" + frame + "," + frame + ",]", "JSON Parse error: Unexpected comma at the end of array expression");
shouldThrow(frame + "," + frame, "JSON Parse error: Unable to parse JSON string");
shouldThrow('[{"items":[' + frame + "]},{\"items\":[" + frame + ", " + frame + " 3]}]", "JSON Parse error: Expected ']'");
