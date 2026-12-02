//@ runDefault("--useDollarVM=1")
//@ skip if $hostOS == "playstation"

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected: ${expected}`);
}

const cases = [
    // The time zone names need 16-bit.
    { language: "ja-JP", timeZone: "America/New_York", summerOffset: "-0400", winterOffset: "-0500", is8Bit: false },
    // The time zone names are Latin-1, but not ASCII.
    { language: "de-DE", timeZone: "Europe/Berlin", summerOffset: "+0200", winterOffset: "+0100", is8Bit: true },
];

function run(index) {
    if (index === cases.length)
        return;

    let { language, timeZone, summerOffset, winterOffset, is8Bit } = cases[index];
    $vm.setUserPreferredLanguages([language]);
    shouldBe($vm.setHostTimeZone(timeZone), true);

    // The time zone name is recomputed on VM entry, so observe it from a fresh turn.
    setTimeout(() => {
        for (let [month, dateString, offset] of [[6, "Wed Jul 03 2024", summerOffset], [0, "Wed Jan 03 2024", winterOffset]]) {
            let date = new Date(2024, month, 3, 1, 2, 3);
            shouldBe(date.toDateString(), dateString);
            let timeString = date.toTimeString();
            shouldBe(timeString.startsWith(`01:02:03 GMT${offset} (`), true);
            shouldBe(timeString.endsWith(")"), true);
            shouldBe(date.toString(), dateString + " " + timeString);
            for (let string of [timeString, date.toString()]) {
                shouldBe(/[^\x00-\x7f]/.test(string), true);
                shouldBe(/[^\x00-\xff]/.test(string), !is8Bit);
                shouldBe(is8BitString(string), is8Bit);
            }
        }
        run(index + 1);
    }, 0);
}

run(0);
