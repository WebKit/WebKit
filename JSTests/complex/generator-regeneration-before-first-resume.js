function* gen(seed)
{
    let a = seed + 1;
    let b = { value: seed + 2 };
    let c = [seed + 3];
    let d = `${seed + 4}`;
    let e = seed + 5;
    let resumed = yield a;
    yield a + b.value + c[0] + Number(d) + e + resumed;
    return a + b.value + c[0] + Number(d) + e;
}

async function* asyncGen(seed)
{
    let a = seed + 1;
    let b = { value: seed + 2 };
    let c = [seed + 3];
    let d = `${seed + 4}`;
    let e = seed + 5;
    let resumed = yield a;
    let awaited = await (resumed + b.value);
    yield a + c[0] + Number(d) + e + awaited;
    return a + b.value + c[0] + Number(d) + e;
}

async function asyncFn(seed, p1, p2)
{
    let a = seed + 1;
    let b = { value: seed + 2 };
    let c = [seed + 3];
    let d = `${seed + 4}`;
    let e = seed + 5;
    let first = await p1;
    let second = await p2;
    return a + b.value + c[0] + Number(d) + e + first + second;
}

var g = gen(10);
var ag = asyncGen(10);
var resolveAsyncFn1;
var resolveAsyncFn2;
var afPromise = asyncFn(
    10,
    new Promise((resolve) => { resolveAsyncFn1 = resolve; }),
    new Promise((resolve) => { resolveAsyncFn2 = resolve; })
);
var afResult;
var afError;
afPromise.then((value) => { afResult = value; }, (error) => { afError = error; });

$vm.disableDebuggerModeWhenIdle();
fullGC();
