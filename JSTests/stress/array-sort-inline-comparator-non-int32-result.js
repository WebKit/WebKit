//@ skip if not $jitTests
//@ $skipModes << :lockdown
//@ $skipModes << :enhanced_security
//@ defaultNoEagerRun

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`expected ${expected} but got ${actual}`);
}

function order(array) {
    return array.map(item => item.name).join("");
}

function test(values, expected) {
    // Functions with the same source share code, so make the source unique.
    const sort = new Function("array", `/* ${expected} ${values} */ return array.sort((a, b) => a.value - b.value);`);
    noInline(sort);
    const items = values.map((value, index) => ({ value, name: "abcdefgh"[index] }));
    for (let i = 0; i < testLoopCount; ++i)
        shouldBe(order(sort(items.slice())), expected);

    if (!jscOptions().useExecutableAllocationFuzz && numberOfDFGCompiles(sort) > 3)
        throw new Error(`[${values}]: compiled ${numberOfDFGCompiles(sort)} times`);

    // The compiled code must handle other results of the comparator too.
    const sortValues = values => order(sort(values.map((value, index) => ({ value, name: "abcdefgh"[index] }))));
    shouldBe(sortValues([3, 1, 2]), "bca");
    shouldBe(sortValues([0.3, 0.1, 0.2]), "bca");
    shouldBe(sortValues([2 ** 40, -(2 ** 40), 0]), "bca");
    shouldBe(sortValues([NaN, 1, 0]), "acb");
    shouldBe(sortValues([Infinity, -Infinity, 0]), "bca");
    shouldBe(sortValues(["3", "1", "2"]), "bca");
}

test([3, 1, 2, 0], "dbca");
test([0.75, 0.25, 0.5, 0], "dbca"); // Fractions.
test([3e9, -3e9, 0, -6e9], "dbca"); // Out of Int32 range.
test([undefined, 2, 1, 3], "acbd"); // NaN.
test([-0, 0, -0, 0], "abcd"); // Negative zero.
