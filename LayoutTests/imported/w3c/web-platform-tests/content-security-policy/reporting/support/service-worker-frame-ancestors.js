self.addEventListener("install", event => {
  event.waitUntil(self.skipWaiting());
});

self.addEventListener("activate", event => {
  event.waitUntil(self.clients.claim());
});

self.addEventListener("fetch", event => {
  const url = new URL(event.request.url);
  if (!url.pathname.endsWith("/sw-scope/frame.html"))
    return;

  const id = url.searchParams.get("id") || "";
  const policy = url.searchParams.get("policy") || "'none'";
  const reportURI = url.searchParams.get("reportURI");
  const reportOnly = url.searchParams.get("reportOnly") === "true";
  const directive = reportURI ? `frame-ancestors ${policy}; report-uri ${reportURI}` : `frame-ancestors ${policy}`;
  const headerName = reportOnly ? "Content-Security-Policy-Report-Only" : "Content-Security-Policy";
  const headers = new Headers({
    "Content-Type": "text/html; charset=utf-8",
    [headerName]: directive
  });

  const body = `<!DOCTYPE html>
<script>
  window.top.postMessage({ id: ${JSON.stringify(id)}, state: "loaded" }, "*");
</script>`;

  event.respondWith(new Response(body, { status: 200, headers }));
});
