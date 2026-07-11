// META: script=/common/utils.js

function openWindow(url) {
    const win = window.open(url, "_blank");
    add_completion_callback(() => win && win.close());
    return win;
}

function messageFrom(win) {
    return new Promise((resolve) => {
        window.addEventListener("message", function onMessage(event) {
            if (event.source === win) {
                window.removeEventListener("message", onMessage);
                resolve(event.data);
            }
        });
    });
}

async function fetchCount(id) {
    const response = await fetch("resources/status.py?count=1&id=" + id, { cache: "no-store" });
    return Number(await response.text());
}

async function runFetchCase(fetchOptions) {
    const id = token();
    const url = new URL("resources/preload-loader.h2.py", location);
    url.searchParams.set("preload_path", "recorded-script.py?id=" + id);
    url.searchParams.set("as", "fetch");
    url.searchParams.set("crossorigin", "anonymous");
    url.searchParams.set("wait_key", id);
    url.searchParams.set("use_fetch", "1");
    url.searchParams.set("fetch_options", JSON.stringify(fetchOptions));
    const result = await messageFrom(openWindow(url));
    assert_true(result.parked, "Early Hints preload completed and was parked");
    assert_true(result.ok, "fetch succeeded");
    return result;
}

promise_test(async () => {
    const result = await runFetchCase({ credentials: "omit" });
    assert_false(result.preloadedByEarlyHints, "credentials: omit fetch must not reuse a credentialed Early Hints preload");
}, "A fetch omitting credentials does not reuse a credentialed Early Hints preload");

promise_test(async () => {
    const result = await runFetchCase({ headers: { "X-Custom-Header": "1" } });
    assert_false(result.preloadedByEarlyHints, "fetch with custom headers must not reuse a plain Early Hints preload");
}, "A fetch with custom request headers does not reuse an Early Hints preload");

promise_test(async () => {
    const result = await runFetchCase({ method: "POST" });
    assert_false(result.preloadedByEarlyHints, "POST fetch must not reuse a GET Early Hints preload");
}, "A POST fetch does not reuse a GET Early Hints preload");

promise_test(async () => {
    const result = await runFetchCase({ cache: "no-store" });
    assert_false(result.preloadedByEarlyHints, "cache: no-store fetch must not reuse an Early Hints preload");
}, "A fetch with cache: no-store does not reuse an Early Hints preload");

promise_test(async () => {
    const id = token();
    const resourcePath = "recorded-script.py?cacheable=1&id=" + id;

    const seed = await fetch("resources/" + resourcePath);
    await seed.text();
    assert_equals(await fetchCount(id), 1, "initial request hit the server once");

    const url = new URL("resources/preload-loader.h2.py", location);
    url.searchParams.set("preload_path", resourcePath);
    const result = await messageFrom(openWindow(url));
    assert_true(result.executed, "cached resource still executed");
    assert_equals(await fetchCount(id), 1, "already-cached resource was not redundantly re-fetched by Early Hints");
}, "An Early Hints preload does not redundantly fetch a resource already fresh in the disk cache");
