function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected: ${expected}`);
}

function pad(value, length) {
    return String(value).padStart(length, "0");
}

function expectedISOString(date) {
    let year = date.getUTCFullYear();
    let yearString = year < 0 ? "-" + pad(-year, 6) : year > 9999 ? "+" + pad(year, 6) : pad(year, 4);
    return yearString
        + "-" + pad(date.getUTCMonth() + 1, 2)
        + "-" + pad(date.getUTCDate(), 2)
        + "T" + pad(date.getUTCHours(), 2)
        + ":" + pad(date.getUTCMinutes(), 2)
        + ":" + pad(date.getUTCSeconds(), 2)
        + "." + pad(date.getUTCMilliseconds(), 3)
        + "Z";
}

function check(time) {
    let date = new Date(time);
    let string = date.toISOString();
    shouldBe(string, expectedISOString(date));
    shouldBe(Date.parse(string), time);
}

function utc(year, month = 0, day = 1, hour = 0, minute = 0, second = 0, ms = 0) {
    let date = new Date(0);
    date.setUTCFullYear(year, month, day);
    date.setUTCHours(hour, minute, second, ms);
    return date.getTime();
}

shouldBe(new Date(0).toISOString(), "1970-01-01T00:00:00.000Z");
shouldBe(new Date(-1).toISOString(), "1969-12-31T23:59:59.999Z");
shouldBe(new Date(-400).toISOString(), "1969-12-31T23:59:59.600Z");
shouldBe(new Date(1e12 + 7).toISOString(), "2001-09-09T01:46:40.007Z");

// The years where the format switches between 4 and 6 digits.
shouldBe(new Date(-62167219200000).toISOString(), "0000-01-01T00:00:00.000Z");
shouldBe(new Date(-62167219200001).toISOString(), "-000001-12-31T23:59:59.999Z");
shouldBe(new Date(253402300799999).toISOString(), "9999-12-31T23:59:59.999Z");
shouldBe(new Date(253402300800000).toISOString(), "+010000-01-01T00:00:00.000Z");
shouldBe(new Date(8.64e15).toISOString(), "+275760-09-13T00:00:00.000Z");
shouldBe(new Date(-8.64e15).toISOString(), "-271821-04-20T00:00:00.000Z");

// Every value of each field.
for (let year = 0; year <= 9999; ++year)
    shouldBe(new Date(utc(year)).toISOString(), pad(year, 4) + "-01-01T00:00:00.000Z");
for (let day = 0; day < 366; ++day)
    check(Date.UTC(2024, 0, 1 + day));
for (let hour = 0; hour < 24; ++hour)
    check(Date.UTC(2024, 1, 29, hour));
for (let i = 0; i < 60; ++i) {
    check(Date.UTC(2024, 1, 29, 0, i));
    check(Date.UTC(2024, 1, 29, 0, 0, i));
}
for (let ms = 0; ms < 1000; ++ms) {
    check(ms);
    check(-1 - ms);
}

// No two fields are the same, in both formats.
shouldBe(new Date(utc(1234, 4, 6, 7, 8, 9, 10)).toISOString(), "1234-05-06T07:08:09.010Z");
shouldBe(new Date(utc(12345, 2, 4, 5, 6, 7, 8)).toISOString(), "+012345-03-04T05:06:07.008Z");
shouldBe(new Date(utc(-12345, 2, 4, 5, 6, 7, 8)).toISOString(), "-012345-03-04T05:06:07.008Z");
for (let year of [-271820, -100000, -99999, -9999, -1, 10000, 99999, 100000, 275759])
    check(utc(year, 10, 23, 12, 34, 56, 789));

// The result is a flat 8-bit string.
let date = new Date(Date.UTC(2024, 1, 29, 12, 34, 56, 78));
shouldBe(isRope(date.toISOString()), false);
shouldBe(is8BitString(date.toISOString()), true);
shouldBe(date.toISOString().length, 24);
shouldBe(date.toISOString() + "!", "2024-02-29T12:34:56.078Z!");
shouldBe(({ "2024-02-29T12:34:56.078Z": 42 })[date.toISOString()], 42);
shouldBe(date.toJSON(), "2024-02-29T12:34:56.078Z");
shouldBe(JSON.stringify({ date }), '{"date":"2024-02-29T12:34:56.078Z"}');

let error;
try {
    new Date(NaN).toISOString();
} catch (e) {
    error = e;
}
shouldBe(error instanceof RangeError, true);
