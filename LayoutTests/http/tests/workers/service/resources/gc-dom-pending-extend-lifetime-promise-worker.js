// Keeps extend-lifetime promises that never settle reachable from the global object when the
// service worker is terminated: a waitUntil() promise of a message event and a respondWith()
// promise of a fetch event.
self.pending = [];

async function tellClients(message)
{
    for (const client of await self.clients.matchAll({ includeUncontrolled: true }))
        client.postMessage(message);
}

self.addEventListener("message", (event) => {
    event.waitUntil(new Promise((resolve) => self.pending.push(resolve)));
    event.expando = { event };
    self.pending.push(event);
    event.source.postMessage("waitUntil pending");
});

self.addEventListener("fetch", (event) => {
    if (!event.request.url.includes("gc-dom-never-responds"))
        return;
    event.respondWith(new Promise((resolve) => self.pending.push(resolve)));
    event.waitUntil(new Promise((resolve) => self.pending.push(resolve)));
    self.pending.push(event);
    tellClients("respondWith pending");
});
