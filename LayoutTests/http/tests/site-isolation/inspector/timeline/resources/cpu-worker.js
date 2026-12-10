// An idle worker. It still shows up as a thread in CPU samples, and it always answers inspector commands.
self.onmessage = () => { };
