self.addEventListener("fetch", event => {
    if (!event.request.url.includes("count-requests.py"))
        return;

    // Forward the request to the network but never settle the respondWith promise, so that the fetch event is still pending when the service worker gets stopped.
    event.respondWith(fetch(event.request).then(() => new Promise(() => { })));
});
