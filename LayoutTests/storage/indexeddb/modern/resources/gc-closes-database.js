description("This tests that when IDBDatabase objects are destroyed in garbage collection that their database handles are closed.");

const databaseCount = 20;
const databaseNames = [...Array(databaseCount).keys()].map((i) => "gc-closes-database-" + i);
let hugeUpgradeSucceeded = false;

function done()
{
    finishJSTest();
}

function log(msg)
{
    debug(msg);
}

function deleteDatabase(name)
{
    return new Promise((resolve, reject) => {
        const request = indexedDB.deleteDatabase(name);
        request.onsuccess = () => resolve();
        request.onerror = () => reject("Error deleting database");
    });
}

function createDatabase(name)
{
    return new Promise((resolve, reject) => {
        const request = indexedDB.open(name);
        request.onsuccess = () => resolve();
        request.onerror = () => reject("Error opening database");
    });
}

function spinEventLoop()
{
    return new Promise((resolve) => setTimeout(resolve, 10));
}

async function runTest()
{
    for (const name of databaseNames)
        await deleteDatabase(name);
    log("Databases deleted");

    for (const name of databaseNames)
        await createDatabase(name);
    log("Databases created");

    for (const name of databaseNames) {
        const request = indexedDB.open(name, 928375298375);
        request.onsuccess = () => {
            if (hugeUpgradeSucceeded)
                return;
            hugeUpgradeSucceeded = true;
            log("Huge upgrade open success");
            done();
        };
        request.onerror = () => {
            log("Unexpected error");
            done();
        };
    }

    while (!hugeUpgradeSucceeded) {
        gc();
        await spinEventLoop();
    }
}

runTest().catch((error) => {
    log(error);
    done();
});
