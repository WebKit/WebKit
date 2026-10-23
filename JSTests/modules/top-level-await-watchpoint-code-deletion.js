//@ skip if $secAccel4Removed

let x = 1;

function read() {
    return x;
}

$vm.deleteAllCodeWhenIdle();
await new Promise(resolve => setTimeout(resolve, 0));

for (let i = 0; i < testLoopCount; i++)
    read();

x = 2;
if (read() !== 2)
    throw new Error("Expected 2, got " + read());

x = 3;
if (read() !== 3)
    throw new Error("Expected 3, got " + read());
