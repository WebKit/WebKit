TestPage.registerInitializer(function() {

const middleOrigin = "http://127.0.0.1:8000";
const leafOrigin = "http://localhost:8000";
const leafDatabaseName = "BackForwardCacheLeafDatabase";

function localStorageObjects() {
    return WI.domStorageManager.domStorageObjects.filter((domStorage) => domStorage.isLocalStorage());
}

function leafDatabases() {
    return WI.indexedDBManager.indexedDatabases.filter((indexedDatabase) => indexedDatabase.securityOrigin === leafOrigin && indexedDatabase.name === leafDatabaseName);
}

// Nothing reports when the storage managers have caught up with the frame model, so poll.
async function waitFor(predicate) {
    for (let attempt = 0; attempt < 30; ++attempt) {
        if (predicate())
            return;
        await Promise.delay(100);
    }
}

async function logLocalStorage(label) {
    let hasBothOrigins = () => [middleOrigin, leafOrigin].every((origin) => InspectorTest.SiteIsolationStorage.objectForOrigin(origin, true));
    await waitFor(hasBothOrigins);

    InspectorTest.log(`Local storage origins ${label}:`);
    InspectorTest.log(localStorageObjects().map((domStorage) => domStorage.id.securityOrigin).sort().join("\n"));

    for (let [origin, writer] of [[middleOrigin, "middle"], [leafOrigin, "leaf"]]) {
        let domStorage = InspectorTest.SiteIsolationStorage.objectForOrigin(origin, true);
        if (!domStorage) {
            InspectorTest.fail(`Should have local storage for ${origin}.`);
            continue;
        }

        let [error, entries] = await promisify((callback) => { domStorage.getEntries(callback); });
        InspectorTest.expectNull(error, `Should read the local storage of ${origin}.`);
        InspectorTest.expectEqual(JSON.stringify(entries), JSON.stringify([["writer", writer]]), `The local storage of ${origin} should have the ${writer} frame's entry.`);
    }
}

window.addBackForwardCacheStorageTestCase = function addBackForwardCacheStorageTestCase(suite, {name, navigationLabel, navigationExpression}) {
    suite.addTestCase({
        name,
        description: "After going back to a page restored from the back/forward cache, the origins of the restored subframes have their storage.",
        async test() {
            await logLocalStorage("before navigation");

            await navigateAndWaitForLeafFrame(navigationLabel, navigationExpression);

            InspectorTest.log("Going back...");
            InspectorTest.deferOutputUntilTestPageIsReloaded();
            InspectorTest.evaluateInPage(`history.back();`);
            await InspectorTest.awaitEvent(FrontendTestHarness.Event.TestPageDidLoad);

            await logLocalStorage("after going back");

            // The leaf frame may create its database after the frontend first lists its origin's databases, so check only after going back.
            await waitFor(() => leafDatabases().length);
            InspectorTest.expectEqual(leafDatabases().length, 1, `The leaf frame's database should be listed once for ${leafOrigin}.`);
        },
    });
};

});
