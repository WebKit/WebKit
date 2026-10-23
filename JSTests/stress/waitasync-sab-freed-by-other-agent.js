//@ skip if $secAccel4Removed

const count = 50;

$.agent.start(`
    $.agent.receiveBroadcast(function(control) {
        var flag = new Int32Array(control);
        for (var i = 0; i < ${count}; i++) {
            $.agent.receiveBroadcast(function(sab) {
                Atomics.waitAsync(new Int32Array(sab), 0, 0);
            });
        }
        gc();
        $.agent.report("waiting");
        (function poll() {
            if (Atomics.load(flag, 0))
                $.agent.report("done");
            else
                setTimeout(poll, 1);
        })();
    });
`);

var control = new SharedArrayBuffer(4);
$.agent.broadcast(control);
(function () {
    for (var i = 0; i < count; i++)
        $.agent.broadcast(new SharedArrayBuffer(8));
})();

while (waitForReport() !== "waiting") { }

for (var i = 0; i < 10; i++) {
    fullGC();
    new Int32Array(256);
}

Atomics.store(new Int32Array(control), 0, 1);
while (waitForReport() !== "done") { }
