// Inserts the same filters and filtered boxes into a test and its reference, which only differ in the
// settings for accelerated filters.

function setAcceleratedReferenceFiltersEnabled(enabled)
{
    window.internals?.settings.setAcceleratedReferenceFiltersEnabled?.(enabled);
}

const grainPrimitives = `
    <feTurbulence type="fractalNoise" baseFrequency="7.13"/>
    <feColorMatrix type="saturate" values="0"/>
    <feComponentTransfer>
        <feFuncA type="linear" slope=".02"/>
    </feComponentTransfer>
    <feBlend in2="SourceGraphic"/>`;

const alphaSlopePrimitives = `
    <feComponentTransfer>
        <feFuncA type="linear" slope="5"/>
    </feComponentTransfer>`;

function insertFilters(filters)
{
    const markup = filters.map(({ primitives, attributes = "" }, index) => `<filter id="filter-${index}" ${attributes}>${primitives}</filter>`);
    document.body.insertAdjacentHTML("beforeend", `<svg>${markup.join("")}</svg>`);
}

function insertFilteredBoxes(filters)
{
    insertFilters(filters);
    const boxes = filters.map(({ background = "gradient" }, index) => `<div class="box ${background}" style="filter: url(#filter-${index})"></div>`);
    document.body.insertAdjacentHTML("beforeend", boxes.join(""));
}
