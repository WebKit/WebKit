insertFilters([
    { primitives: alphaSlopePrimitives },
    { primitives: `<feTurbulence type="fractalNoise" baseFrequency="0.02" numOctaves="2"/><feColorMatrix type="saturate" values="0"/><feComponentTransfer><feFuncA type="linear" slope="0.5"/></feComponentTransfer><feBlend in2="SourceGraphic"/>` },
]);

document.body.insertAdjacentHTML("beforeend", `
    <div class="tiled">
        <div class="large" style="filter: url(#filter-0)"></div>
        <div class="large" style="filter: url(#filter-1)"></div>
    </div>`);
