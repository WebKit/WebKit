//@ runDefault("--watchdog=100", "--watchdog-exception-ok", "--useConcurrentJIT=0", "--thresholdForFTLOptimizeAfterWarmUp=1000")

function spin(string, limit) {
    let i = 0;
    while (/^on[A-Z]/.test(string)) {
        i = (i + 1) & 0xff;
        if (i === limit)
            break;
    }
}
noInline(spin);

for (let i = 0; i < testLoopCount; ++i)
    spin(i & 1 ? "onClick" : "class", 5);

spin("onClick", -1);
throw new Error("The watchdog should have terminated the loop");
