self.onconnect = function(event) {
    new OffscreenCanvas(1, 1).getContext("webgl");
    event.ports[0].postMessage("getContext returned");
};
