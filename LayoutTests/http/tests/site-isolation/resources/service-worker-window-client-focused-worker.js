self.addEventListener("message", async event => {
    const windows = await self.clients.matchAll({ type: "window", includeUncontrolled: true });
    event.source.postMessage(windows.map(client => client.focused).join(","));
});
