importScripts("../../../resources/js-test.js");

description("Test that the navigator.storage wrapper in a dedicated worker preserves custom properties and WeakMap membership across garbage collection.");

var weakMap = new WeakMap;

// GCController is window-only. WebKitTestRunner exposes $vm in workers too.
shouldBeUndefined("navigator.storage.customProperty");
evalAndLog("navigator.storage.customProperty = 1");
evalAndLog("weakMap.set(navigator.storage, 1)");
$vm.gc();
shouldBe("navigator.storage.customProperty", "1");
shouldBeTrue("weakMap.has(navigator.storage)");

setTimeout(function() {
    $vm.gc();
    shouldBe("navigator.storage.customProperty", "1");
    shouldBeTrue("weakMap.has(navigator.storage)");
    finishJSTest();
}, 0);
