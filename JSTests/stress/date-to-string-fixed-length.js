function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected: ${expected}`);
}

const weekdays = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
const months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];

function pad(value, length) {
    return String(value).padStart(length, "0");
}

function yearString(year) {
    return (year < 0 ? "-" : "") + pad(Math.abs(year), 4);
}

function expectedUTCString(date) {
    return `${weekdays[date.getUTCDay()]}, ${pad(date.getUTCDate(), 2)} ${months[date.getUTCMonth()]} ${yearString(date.getUTCFullYear())} ${pad(date.getUTCHours(), 2)}:${pad(date.getUTCMinutes(), 2)}:${pad(date.getUTCSeconds(), 2)} GMT`;
}

function expectedDateString(date) {
    return `${weekdays[date.getDay()]} ${months[date.getMonth()]} ${pad(date.getDate(), 2)} ${yearString(date.getFullYear())}`;
}

function expectedTimeStringWithoutName(date) {
    // getTimezoneOffset() is UTC - local.
    let offset = -date.getTimezoneOffset();
    let absoluteOffset = Math.abs(offset);
    return `${pad(date.getHours(), 2)}:${pad(date.getMinutes(), 2)}:${pad(date.getSeconds(), 2)} GMT${offset < 0 ? "-" : "+"}${pad(Math.floor(absoluteOffset / 60), 2)}${pad(absoluteOffset % 60, 2)}`;
}

function check(date) {
    shouldBe(date.toUTCString(), expectedUTCString(date));
    shouldBe(date.toDateString(), expectedDateString(date));

    let timeString = date.toTimeString();
    let expected = expectedTimeStringWithoutName(date);
    shouldBe(timeString.slice(0, expected.length), expected);
    let name = timeString.slice(expected.length);
    if (name) {
        shouldBe(name.startsWith(" ("), true);
        shouldBe(name.endsWith(")"), true);
    }
    shouldBe(date.toString(), date.toDateString() + " " + timeString);
}

function utc(year, month = 0, day = 1, hour = 0, minute = 0, second = 0) {
    let date = new Date(0);
    date.setUTCFullYear(year, month, day);
    date.setUTCHours(hour, minute, second);
    return date;
}

shouldBe(new Date(0).toUTCString(), "Thu, 01 Jan 1970 00:00:00 GMT");
shouldBe(new Date(-1).toUTCString(), "Wed, 31 Dec 1969 23:59:59 GMT");
shouldBe(utc(1234, 4, 6, 7, 8, 9).toUTCString(), "Sat, 06 May 1234 07:08:09 GMT");

// The years where the number of digits or the sign changes.
shouldBe(utc(0).toUTCString(), "Sat, 01 Jan 0000 00:00:00 GMT");
shouldBe(new Date(utc(0).getTime() - 1).toUTCString(), "Fri, 31 Dec -0001 23:59:59 GMT");
shouldBe(new Date(253402300799999).toUTCString(), "Fri, 31 Dec 9999 23:59:59 GMT");
shouldBe(new Date(253402300800000).toUTCString(), "Sat, 01 Jan 10000 00:00:00 GMT");
shouldBe(new Date(8.64e15).toUTCString(), "Sat, 13 Sep 275760 00:00:00 GMT");
shouldBe(new Date(-8.64e15).toUTCString(), "Tue, 20 Apr -271821 00:00:00 GMT");
for (let year of [-271820, -100000, -99999, -10000, -9999, -1000, -999, -100, -99, -10, -9, -1, 0, 1, 9, 10, 99, 100, 999, 1000, 9999, 10000, 99999, 100000, 275759])
    check(utc(year, 10, 23, 12, 34, 56));
check(new Date(8.64e15));
check(new Date(-8.64e15));

// Every value of each field.
for (let day = 0; day < 366; ++day)
    check(utc(2024, 0, 1 + day));
for (let hour = 0; hour < 24; ++hour)
    check(utc(2024, 1, 29, hour));
for (let i = 0; i < 60; ++i) {
    check(utc(2024, 1, 29, 0, i));
    check(utc(2024, 1, 29, 0, 0, i));
}

// The result is a flat string, and it is 8-bit unless the time zone name needs 16-bit.
let date = utc(2024, 1, 29, 12, 34, 56);
for (let string of [date.toString(), date.toUTCString(), date.toDateString(), date.toTimeString(), Date()]) {
    shouldBe(isRope(string), false);
    shouldBe(is8BitString(string), !/[^\x00-\xff]/.test(string));
}

for (let name of ["toString", "toUTCString", "toDateString", "toTimeString"])
    shouldBe(new Date(NaN)[name](), "Invalid Date");
