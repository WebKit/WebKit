function waitForDtlsConnected(transport)
{
    if (transport.state === "connected")
        return Promise.resolve();
    return new Promise((resolve, reject) => {
        transport.onstatechange = () => {
            if (transport.state === "connected")
                resolve();
            else if (transport.state === "failed")
                reject("DTLS transport failed");
        };
    });
}

async function connectWithDataChannel(test)
{
    const pc1 = new RTCPeerConnection();
    const pc2 = new RTCPeerConnection();
    test.add_cleanup(() => {
        pc1.close();
        pc2.close();
    });

    pc1.onicecandidate = (event) => pc2.addIceCandidate(event.candidate);
    pc2.onicecandidate = (event) => pc1.addIceCandidate(event.candidate);

    pc1.createDataChannel("test");

    await pc1.setLocalDescription();
    await pc2.setRemoteDescription(pc1.localDescription);
    await pc2.setLocalDescription();
    await pc1.setRemoteDescription(pc2.localDescription);

    await Promise.all([waitForDtlsConnected(pc1.sctp.transport), waitForDtlsConnected(pc2.sctp.transport)]);
    return [pc1, pc2];
}
