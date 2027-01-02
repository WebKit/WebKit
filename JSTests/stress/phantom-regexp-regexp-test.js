function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

function concat(a, b) {
    return a + b;
}
noInline(concat);

function test(string, escape, exit) {
    const regExp = /o(a)/;
    regExp.lastIndex = 42;
    const result = regExp.test(string);
    if (exit) {
        OSRExit();
        return regExp;
    }
    if (escape)
        return regExp;
    return result;
}
noInline(test);

function checkRegExp(regExp) {
    shouldBe(regExp.source, "o(a)");
    shouldBe(regExp.lastIndex, 42);
}

function checkLastMatch(leftContext) {
    shouldBe(RegExp.leftContext, leftContext);
    shouldBe(RegExp.$1, "a");
}

for (let i = 0; i < testLoopCount; ++i) {
    switch (i & 3) {
    case 0:
        shouldBe(test("Cocoa", false, false), true);
        shouldBe(test("Matcha", false, false), false);
        checkLastMatch("Coc");
        break;
    case 1:
        shouldBe(test("\u3042oa", false, false), true);
        shouldBe(test("\u3042ob", false, false), false);
        checkLastMatch("\u3042");
        break;
    case 2:
        shouldBe(test(concat("Cappuccino, Matcha and Coco", "a"), false, false), true);
        shouldBe(test(concat("Cappuccino, Matcha and Coco", "b"), false, false), false);
        checkLastMatch("Cappuccino, Matcha and Coc");
        break;
    case 3:
        checkRegExp(test("Boat", true, false));
        checkLastMatch("B");
        break;
    }
}

checkRegExp(test("Toast", false, true));
checkLastMatch("T");
