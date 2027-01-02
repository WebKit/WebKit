self.addEventListener("install", event => {
    event.waitUntil(fetch("blocking-script.py" + self.location.search));
});
