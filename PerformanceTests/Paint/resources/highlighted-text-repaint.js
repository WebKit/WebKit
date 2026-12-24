const columnCount = 3;
const wordsPerColumn = 1200;
const repaintsPerRun = 20;

function buildDocument({ words, direction, wordsPerHighlight })
{
    const doc = document.getElementById("doc");
    const highlight = new Highlight;
    for (let column = 0; column < columnCount; ++column) {
        let text = "";
        const wordRanges = [];
        for (let i = 0; i < wordsPerColumn; ++i) {
            const word = words[Math.floor(Math.random() * words.length)];
            if (!(i % wordsPerHighlight))
                wordRanges.push([text.length, text.length + word.length]);
            text += word + " ";
        }
        const element = document.createElement("div");
        element.dir = direction;
        element.textContent = text;
        doc.append(element);
        for (const [start, end] of wordRanges) {
            const range = document.createRange();
            range.setStart(element.firstChild, start);
            range.setEnd(element.firstChild, end);
            highlight.add(range);
        }
    }
    CSS.highlights.set("words", highlight);
}

// Changing the body's background repaints everything without layout. The message arrives after the rendering update.
function measureRepaints(remaining, total, done)
{
    requestAnimationFrame(() => {
        const start = PerfTestRunner.now();
        document.body.style.backgroundColor = remaining % 2 ? "rgb(255, 255, 255)" : "rgb(254, 254, 254)";
        const channel = new MessageChannel;
        channel.port1.onmessage = () => {
            total += PerfTestRunner.now() - start;
            if (remaining > 1)
                measureRepaints(remaining - 1, total, done);
            else
                done(total);
        };
        channel.port2.postMessage(0);
    });
}

function measureHighlightedTextRepaint({ description, words, direction = "ltr", wordsPerHighlight })
{
    buildDocument({ words, direction, wordsPerHighlight });

    PerfTestRunner.prepareToMeasureValuesAsync({
        description,
        unit: "ms",
        done() {
            CSS.highlights.clear();
            document.getElementById("doc").remove();
        },
    });

    function run()
    {
        measureRepaints(repaintsPerRun, 0, total => {
            if (PerfTestRunner.measureValueAsync(total))
                run();
        });
    }
    run();
}
