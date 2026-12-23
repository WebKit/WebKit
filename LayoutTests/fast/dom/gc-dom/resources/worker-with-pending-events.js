var keep = [];

function makeEvents()
{
    for (var i = 0; i < 50; ++i) {
        var event = new CustomEvent("custom", { detail: { index: i } });
        event.expando = { self: event };
        keep.push(event);
        keep.push(new MessageEvent("message", { data: { payload: new ArrayBuffer(64) } }));
        keep.push(new ErrorEvent("error", { error: new Error("e" + i) }));
        keep.push(new PromiseRejectionEvent("unhandledrejection", { promise: Promise.resolve(), reason: i }));
    }
}

function queueEvents()
{
    var channel = new MessageChannel();
    channel.port1.onmessage = function(event) { keep.push(event); channel.port2.postMessage(event.data); };
    for (var i = 0; i < 20; ++i)
        channel.port2.postMessage({ index: i, buffer: new ArrayBuffer(128) });

    var target = new EventTarget();
    target.addEventListener("tick", function(event) { keep.push(event); });
    for (var i = 0; i < 20; ++i)
        setTimeout(function() { target.dispatchEvent(new Event("tick")); }, 0);

    for (var i = 0; i < 10; ++i)
        Promise.reject(new Error("rejected " + i));

    var reader = new FileReader();
    reader.onprogress = function(event) { keep.push(event); };
    reader.readAsArrayBuffer(new Blob([new ArrayBuffer(1 << 16)]));
    if (self.indexedDB) {
        var request = indexedDB.open("gc-dom-worker-teardown-" + Math.random());
        request.onsuccess = request.onupgradeneeded = function(event) { keep.push(event); };
    }
}

self.onmessage = function(event) {
    makeEvents();
    queueEvents();
    if (event.data == "close") {
        postMessage("closing");
        self.close();
        makeEvents();
        return;
    }
    postMessage("ready");
    function spin() {
        makeEvents();
        queueEvents();
        setTimeout(spin, 0);
    }
    spin();
};
