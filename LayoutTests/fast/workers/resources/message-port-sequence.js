onmessage = event => {
    const command = event.data;
    const port = event.ports[0];

    if (command.command == "send-port") {
        // The first message pairs the ports. The receiver reports ready once it took it.
        self.sendPort = port;
        port.postMessage("pair");
        return;
    }

    if (command.command == "start-send-port") {
        const port = self.sendPort;
        for (let sequence = 0; sequence < 50; ++sequence)
            port.postMessage(sequence);
        const channel = new MessageChannel;
        port.postMessage("port", [channel.port2]);
        let sequence = 0;
        const interval = setInterval(() => {
            for (let i = 0; i < 5 && sequence < 400; ++i)
                channel.port1.postMessage(sequence++);
            if (sequence == 400)
                clearInterval(interval);
        }, 1);
        return;
    }

    if (command.command == "receive-port") {
        port.onmessage = event => {
            if (event.data == "pair")
                postMessage("ready");
            if (event.data != "port")
                return;
            let next = 0;
            let inOrder = true;
            event.ports[0].onmessage = event => {
                if (event.data != next)
                    inOrder = false;
                next = event.data + 1;
                if (next == 400)
                    postMessage({ inOrder, next });
            };
        };
        return;
    }

    if (command.command == "send") {
        // A later send command continues on the port of the first one.
        const port = self.sendPort = event.ports[0] || self.sendPort;
        let sequence = command.from;
        const end = command.from + command.count;
        const interval = setInterval(() => {
            for (let i = 0; i < 5 && sequence < end; ++i)
                port.postMessage(sequence++);
            if (sequence < end)
                return;
            clearInterval(interval);
            if (command.transferAfter)
                postMessage("transfer", [port]);
        }, 1);
        return;
    }

    let next = command.expected;
    let inOrder = true;
    port.onmessage = event => {
        if (event.data != next)
            inOrder = false;
        next = event.data + 1;
        if (next == command.transferAt) {
            port.onmessage = null;
            postMessage({ inOrder, next }, [port]);
            return;
        }
        if (next == command.until)
            postMessage({ inOrder, next });
    };
};
