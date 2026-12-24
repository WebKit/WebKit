const textLength = 3000;
const lookupCount = 3000;

function createText(words)
{
    let text = "";
    while (text.length < textLength)
        text += words[Math.floor(Math.random() * words.length)] + " ";
    return text;
}

function measureTextPositionLookups({ description, words, direction = "ltr", width })
{
    const target = document.createElement("div");
    target.dir = direction;
    target.style.font = "16px Times";
    target.style.width = width;
    target.textContent = createText(words);
    document.body.prepend(target);

    const textNode = target.firstChild;
    const range = document.createRange();
    const bounds = target.getBoundingClientRect();
    const visibleWidth = Math.min(bounds.right, innerWidth) - bounds.left;
    const visibleHeight = Math.min(bounds.bottom, innerHeight) - bounds.top;

    PerfTestRunner.measureTime({
        description,
        run() {
            for (let i = 0; i < lookupCount; ++i) {
                document.caretRangeFromPoint(bounds.left + i * 37 % visibleWidth, bounds.top + i * 19 % visibleHeight);

                const offset = i * 41 % (textLength - 15);
                range.setStart(textNode, offset);
                range.collapse(true);
                range.getBoundingClientRect();

                range.setEnd(textNode, offset + 15);
                range.getBoundingClientRect();
            }
        },
        done() {
            target.remove();
        },
    });
}
