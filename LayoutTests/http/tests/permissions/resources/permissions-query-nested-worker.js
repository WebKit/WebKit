onmessage = () => {
    navigator.permissions.query({ name: "geolocation" }).then(
        (status) => postMessage("resolved: " + status.state),
        (error) => postMessage("rejected: " + error.name));
};
