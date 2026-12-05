// Runs the worker variants of a test of copyTo() of the VideoFrame of a canvas. The query of the
// script URL names the API of the canvas, "webgpu" or "webgl".
importScripts("../../../resources/testharness.js", "videoframe-copyto-utilities.js", `videoframe-copyto-${self.location.search.substring(1)}.js`);
done();
