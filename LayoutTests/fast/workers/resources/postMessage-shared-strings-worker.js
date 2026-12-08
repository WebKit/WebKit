onmessage = function(event) {
    var value = event.data;
    postMessage({
        echoed: value,
        concatenated: value.items.map(function(item) { return item.name + item.wide; }).join("|")
    });
};
