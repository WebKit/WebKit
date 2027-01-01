//@ requireOptions("--useTemporal=1")

// Temporal.PlainDateTime.prototype.toJSON includes the calendar when it is not iso8601.
// https://bugs.webkit.org/show_bug.cgi?id=337683
// https://tc39.es/proposal-temporal/#sec-temporal.plaindatetime.prototype.tojson

function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(`${message}: expected ${String(expected)} but got ${String(actual)}`);
}

const calendars = Intl.supportedValuesOf("calendar");
shouldBe(calendars.includes("gregory"), true, "gregory is supported");

for (const calendar of calendars) {
    const dateTime = new Temporal.PlainDateTime(2026, 12, 27, 1, 2, 3, 4, 5, 6, calendar);
    const id = dateTime.calendarId;
    const expected = "2026-12-27T01:02:03.004005006" + (id === "iso8601" ? "" : `[u-ca=${id}]`);

    shouldBe(dateTime.toJSON(), expected, `${calendar} toJSON()`);
    shouldBe(dateTime.toJSON(), dateTime.toString(), `${calendar} toJSON() and toString()`);
    shouldBe(JSON.stringify({ dateTime }), `{"dateTime":"${expected}"}`, `${calendar} JSON.stringify()`);

    const roundTripped = Temporal.PlainDateTime.from(JSON.parse(JSON.stringify(dateTime)));
    shouldBe(roundTripped.calendarId, id, `${calendar} round trip calendarId`);
    shouldBe(roundTripped.equals(dateTime), true, `${calendar} round trip equals()`);
}

// toJSON() ignores its arguments, so it must not read any options.
const gregorian = new Temporal.PlainDateTime(1976, 11, 18, 15, 23, 0, 0, 0, 0, "gregory");
const options = { get calendarName() { throw new Error("toJSON() should not read options"); } };
shouldBe(gregorian.toJSON(options), "1976-11-18T15:23:00[u-ca=gregory]", "toJSON() with an argument");
