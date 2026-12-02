if (this.importScripts) {
    importScripts('../../../resources/js-test.js');
    importScripts('shared.js');
}

description("Regression test to ensure that IndexedDB connections don't leak");

setDBNameFromPath();
doFirstOpen();

function doFirstOpen()
{
    preamble();

    evalAndLog("request = indexedDB.open(dbname, 1)");
    evalAndLog("sawUpgradeNeeded1 = false");
    request.onerror = unexpectedErrorCallback;
    request.onblocked = unexpectedBlockedCallback;
    request.onupgradeneeded = function onUpgradeNeeded1() {
        preamble();
        evalAndLog("sawUpgradeNeeded1 = true");
    };
    request.onsuccess = function onOpenSuccess1() {
        preamble();
        shouldBeTrue("sawUpgradeNeeded1");
        evalAndLog("db = request.result");
        evalAndLog("db.close()");

        doSecondOpen();
    };
}

function doSecondOpen()
{
    preamble();

    evalAndLog("request = indexedDB.open(dbname, 1)");
    request.onerror = unexpectedErrorCallback;
    request.onblocked = unexpectedBlockedCallback;
    request.onupgradeneeded = unexpectedUpgradeNeededCallback;
    request.onsuccess = function onOpenSuccess2() {
        preamble();
        evalAndLog("db = request.result");

        evalAndLog("db = null");
        evalAndLog("request = null");

        debug("Run GC outside of request's callback via setTimeout()");
        setTimeout( function() {
            evalAndLog("window.gc()");
            doThirdOpen();
        }, 0);
    };
}

function doThirdOpen()
{
    preamble();

    evalAndLog("request = indexedDB.open(dbname, 2)");
    evalAndLog("sawUpgradeNeeded3 = false");
    request.onerror = unexpectedErrorCallback;
    // Conservative stack scanning may keep the second connection's wrapper alive past the
    // first GC, in which case this open is blocked. A blocked open stays pending and proceeds
    // once the old connection is closed, so keep running GC from a fresh stack until it does.
    // A real leak would still cause the test to fail.
    request.onblocked = function onBlocked3() {
        let remainingGCAttempts = 20;
        function retryGC() {
            if (sawUpgradeNeeded3)
                return;
            if (!remainingGCAttempts--) {
                testFailed("Connection was not closed after garbage collection");
                finishJSTest();
                return;
            }
            gc();
            setTimeout(retryGC, 10);
        }
        setTimeout(retryGC, 0);
    };
    request.onupgradeneeded = function onUpgradeNeeded2() {
        preamble();
        evalAndLog("sawUpgradeNeeded3 = true");
    };
    request.onsuccess = function onOpenSuccess3() {
        preamble();
        shouldBeTrue("sawUpgradeNeeded3");
        evalAndLog("db = request.result");
        evalAndLog("db.close()");

        finishJSTest();
    };
}
