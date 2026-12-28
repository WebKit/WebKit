self.addEventListener("fetch", (event) => {
    if (event.request.url.includes("sanitized-error-test"))
        event.respondWith(Response.error());
});
