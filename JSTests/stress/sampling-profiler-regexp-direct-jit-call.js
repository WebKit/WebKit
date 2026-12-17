//@ requireOptions("--useExecutableAllocationFuzz=false")

if (platformSupportsSamplingProfiler()) {
    function testOne(regExp, input) {
        return regExp.test(input);
    }
    noInline(testOne);

    function searchOne(input, regExp) {
        return input.search(regExp);
    }
    noInline(searchOne);

    const testRegExp = new RegExp("[xy]*z");
    const searchRegExp = new RegExp("[xy]*w");
    const shortInput = "xyxy";
    const longInput = "xy".repeat(500);

    for (let i = 0; i < testLoopCount; ++i) {
        if (testOne(testRegExp, shortInput))
            throw new Error("bad test result");
        if (searchOne(shortInput, searchRegExp) !== -1)
            throw new Error("bad search result");
    }

    function testFrames() {
        if (testOne(testRegExp, longInput))
            throw new Error("bad test result");
    }

    function searchFrames() {
        if (searchOne(longInput, searchRegExp) !== -1)
            throw new Error("bad search result");
    }

    load("./sampling-profiler/samplingProfiler.js", "caller relative");

    const options = jscOptions();
    const dfgCanInlineRegExpBuiltins = options.useJIT && options.useDFGJIT && options.useLLIntICs;
    const expectsDirectCall = dfgCanInlineRegExpBuiltins && options.useRegExpJIT;

    function runTestUnder(func, callerPath, regExpName) {
        const root = makeNode("<root>");
        const startTime = Date.now();
        do {
            for (let i = 0; i < 10; ++i)
                func();
            updateCallingContextTree(root);
            let node = root;
            for (const name of ["(program)", "runTestUnder", ...callerPath])
                node = node?.children[name];
            if (node && (expectsDirectCall ? node.children[regExpName] : doesTreeHaveStackTrace(node, regExpName)))
                return;
        } while (Date.now() - startTime < 50000);
        dumpTree(root);
        throw new Error("Bad stack trace for " + regExpName);
    }

    runTestUnder(testFrames, ["testFrames", "testOne"], "/[xy]*z/");
    runTestUnder(searchFrames, ["searchFrames", "searchOne"], "/[xy]*w/");
}
