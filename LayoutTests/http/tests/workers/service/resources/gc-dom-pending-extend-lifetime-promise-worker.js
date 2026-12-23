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
