export function getPosition(options) {
    return new Promise((resolve, reject) =>
        navigator.geolocation.getCurrentPosition(resolve, reject, options),
    );
}

export function watchOnce(options) {
    const { promise, resolve, reject } = Promise.withResolvers();
    const watchId = navigator.geolocation.watchPosition(
        resolve,
        reject,
        options,
    );
    return promise.finally(() => navigator.geolocation.clearWatch(watchId));
}

export function expectCoarse(testLabel, actualCoords, expectedCoords) {
    debug("");
    debug(testLabel);
    expectTrue(
        Math.abs(actualCoords.latitude - expectedCoords.latitude) < 0.0001,
        `latitude is within 0.0001 of ${expectedCoords.latitude}`,
    );
    expectTrue(
        Math.abs(actualCoords.longitude - expectedCoords.longitude) < 0.0001,
        `longitude is within 0.0001 of ${expectedCoords.longitude}`,
    );
    expectTrue(
        actualCoords.accuracy === 5000,
        "accuracy is 5000 m, so the position was coarsened once",
    );
    expectTrue(actualCoords.altitude === null, "altitude is null");
    expectTrue(
        actualCoords.altitudeAccuracy === null,
        "altitudeAccuracy is null",
    );
    expectTrue(actualCoords.speed === null, "speed is null");
    expectTrue(actualCoords.heading === null, "heading is null");
    expectTrue(actualCoords.floorLevel === null, "floorLevel is null");
}
