// Helpers for report-initial-and-current-size.py?hold=<token>, which holds its response until the
// test releases it, letting tests synchronize with in-flight navigations without fixed waits.

const reportPath = "/site-isolation/resources/report-initial-and-current-size.py";

function makeHoldToken(name)
{
    return `${name}-${Math.random().toString(36).slice(2)}`;
}

async function waitForHeldRequest(token)
{
    while (true) {
        const response = await fetch(`${reportPath}?mode=arrived&token=${token}`, { cache: "no-store" });
        if ((await response.text()) === "yes")
            return;
        await new Promise(resolve => setTimeout(resolve, 10));
    }
}

async function releaseHeldRequest(token)
{
    await fetch(`${reportPath}?mode=release&token=${token}`, { cache: "no-store" });
}

function reportSize(frame)
{
    return new Promise(resolve => {
        function onMessage(event)
        {
            if (event.source !== frame.contentWindow || !event.data || !("innerWidth" in event.data))
                return;
            window.removeEventListener("message", onMessage);
            resolve(event.data);
        }
        window.addEventListener("message", onMessage);
        frame.contentWindow.postMessage("report", "*");
    });
}
