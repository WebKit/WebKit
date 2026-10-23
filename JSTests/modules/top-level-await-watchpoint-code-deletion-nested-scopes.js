//@ skip if $secAccel4Removed

try {
    throw 1;
} catch (e) {
    let y = 1;
    const readE = () => e;
    const readY = () => y;

    $vm.deleteAllCodeWhenIdle();
    await new Promise(resolve => setTimeout(resolve, 0));

    for (let i = 0; i < testLoopCount; i++) {
        readE();
        readY();
    }

    e = 2;
    if (readE() !== 2)
        throw new Error("Expected catch binding to be 2, got " + readE());

    y = 2;
    if (readY() !== 2)
        throw new Error("Expected block binding to be 2, got " + readY());
}
