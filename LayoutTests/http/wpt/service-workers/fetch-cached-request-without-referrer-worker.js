self.addEventListener("fetch", event => {
    event.respondWith((async () => {
        const cache = await caches.open("fetch-cached-request-without-referrer");
        await cache.put(event.request, new Response("cached"));
        return new Response("cached");
    })());
});
