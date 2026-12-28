fetch("sanitized-error-test").then(() => {
    self.postMessage({ isControlled: !!navigator.serviceWorker.controller, errorName: "", errorMessage: "" });
}, (error) => {
    self.postMessage({ isControlled: !!navigator.serviceWorker.controller, errorName: error.name, errorMessage: error.message });
});
