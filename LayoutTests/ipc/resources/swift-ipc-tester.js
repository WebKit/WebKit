// Every case passes without running when the build has no Swift IPC, so that one expectation file fits both builds.
function swiftIPCTesterTests(receiver, createMessage, releaseMessage)
{
    const targets = ['UI', 'GPU', 'Networking'];
    const timeout = 1000;
    // Sent in place of a length for the null String, with nothing after it.
    const nullStringLength = 0xFFFFFFFF;
    const invalidMessageStringReceivers = { UI: 'WebProcessProxy', GPU: 'GPUConnectionToWebProcess', Networking: 'NetworkConnectionToWebProcess' };

    function hasSwiftTester()
    {
        // Not the tester's own messages: a receiver compiled out by its file's #if keeps its names in IPC.messages.
        return !!(window.IPC && IPC.messages[createMessage] && IPC.messages[`${receiver}_Echo`]);
    }

    function message(name)
    {
        return IPC.messages[`${receiver}_${name}`].name;
    }

    function uint32(value)
    {
        return [{ type: 'uint32_t', value }];
    }

    function replyValue(reply)
    {
        return reply?.arguments?.[0]?.value;
    }

    // Resolves with null when the receiver cancels the reply, which IPC.sendWithPromisedReply never settles on.
    function sendWithReply(target, destination, name, args)
    {
        return new Promise(resolve => IPC.connectionForProcessTarget(target).sendWithAsyncReply(destination, name, args, resolve));
    }

    // Answers null when the receiver cancels the reply, for which IPC.sendSyncMessage throws.
    function sendSync(target, destination, name, args)
    {
        try {
            return IPC.sendSyncMessage(target, destination, name, timeout, args);
        } catch (error) {
            if (error instanceof TypeError && error.message.startsWith('Receiver cancelled the reply'))
                return null;
            throw error;
        }
    }

    function takeInvalidMessageString(target)
    {
        const reply = IPC.sendSyncMessage(target, 0, IPC.messages[`${invalidMessageStringReceivers[target]}_TakeInvalidMessageStringForTesting`].name, timeout, []);
        return reply?.arguments?.[0]?.value ?? '';
    }

    // The testing API hands a Vector<uint32_t> back as its encoding: a uint64_t count, then the values.
    function uint32Values(buffer)
    {
        assert_true(buffer instanceof ArrayBuffer, 'TakeRecorded answers with a vector');
        const view = new DataView(buffer);
        const count = Number(view.getBigUint64(0, true));
        assert_equals(buffer.byteLength, 8 + 4 * count, 'the encoded vector holds its count of values');
        return Array.from({ length: count }, (_, index) => view.getUint32(8 + 4 * index, true));
    }

    // The testing API encodes a struct as its fields, one after another, and null as the null String. With undefined, the point has no label.
    function point(x, y, label, kind)
    {
        const optionalLabel = label === undefined ? [{ type: 'bool', value: 0 }] : [{ type: 'bool', value: 1 }, { type: 'String', value: label }];
        return [{ type: 'int32_t', value: x }, { type: 'int32_t', value: y }, ...optionalLabel, { type: 'uint8_t', value: kind }];
    }

    // The testing API hands a SwiftIPCTestPoint back as its encoding, which starts 8-byte aligned as a reply's first argument.
    function pointBytes(buffer, description)
    {
        assert_true(buffer instanceof ArrayBuffer, `${description} holds a point`);
        return Array.from(new Uint8Array(buffer));
    }

    function decodePoint(buffer)
    {
        assert_true(buffer instanceof ArrayBuffer, 'the reply holds a point');
        const view = new DataView(buffer);
        let offset = 0;
        function read(size, getter)
        {
            offset = Math.ceil(offset / size) * size;
            const value = getter.call(view, offset, true);
            offset += size;
            return value;
        }
        const x = read(4, view.getInt32);
        const y = read(4, view.getInt32);
        // As point() takes it: undefined without a label, null for the null String. is8Bit is how the characters were sent.
        let label;
        let is8Bit;
        if (read(1, view.getUint8)) {
            const length = read(4, view.getUint32);
            if (length === nullStringLength)
                label = null;
            else {
                assert_less_than_equal(length, buffer.byteLength, 'the label fits in the point');
                is8Bit = !!read(1, view.getUint8);
                label = String.fromCharCode(...Array.from({ length }, () => is8Bit ? read(1, view.getUint8) : read(2, view.getUint16)));
            }
        }
        const kind = read(1, view.getUint8);
        assert_equals(offset, buffer.byteLength, 'the encoded point holds nothing else');
        return { x, y, label, is8Bit, kind };
    }

    // Sends the point to the Swift tester, then to the C++ IPCTester, which runs the generated C++ coder both ways.
    async function shiftPointInBoth(target, tester, fields)
    {
        takeInvalidMessageString(target);
        const swift = await sendWithReply(target, tester, message('ShiftPoint'), fields);
        const swiftReason = takeInvalidMessageString(target);
        const cxx = await sendWithReply(target, 0, IPC.messages.IPCTester_ShiftSwiftIPCTestPoint.name, fields);
        return { swift, swiftReason, cxx };
    }

    // Distinct, and never zero, which would make the receiver match every destination.
    let nextIdentifier = 1 + Math.floor(Math.random() * 2 ** 32);

    function createTester(target, allowTestOnlyIPC)
    {
        const identifier = nextIdentifier++;
        // The testing API encodes a bool from a number.
        IPC.sendMessage(target, 0, IPC.messages[createMessage].name, [{ type: 'uint64_t', value: identifier }, { type: 'bool', value: allowTestOnlyIPC ? 1 : 0 }]);
        return identifier;
    }

    function releaseTester(target, identifier)
    {
        const reply = IPC.sendSyncMessage(target, 0, IPC.messages[releaseMessage].name, timeout, [{ type: 'uint64_t', value: identifier }]);
        assert_array_equals(reply?.arguments, [], `the ${releaseMessage} reply in ${target}`);
    }

    async function withTesters(target, allowTestOnlyIPC, count, body)
    {
        const identifiers = Array.from({ length: count }, () => createTester(target, allowTestOnlyIPC));
        try {
            // Once IPCTester answers, it has registered the testers, so later messages go straight to them.
            assert_true(syncFlush(target), `IPCTester answers in ${target}`);
            await body(...identifiers);
        } finally {
            for (const identifier of identifiers)
                releaseTester(target, identifier);
        }
    }

    function swiftTesterTest(body, name)
    {
        promise_test(async () => {
            if (!hasSwiftTester())
                return;
            for (const target of targets)
                await body(target);
        }, name);
    }

    swiftTesterTest(target => withTesters(target, true, 1, async tester => {
        assert_equals(replyValue(await sendWithReply(target, tester, message('Echo'), uint32(7))), 7, `Echo in ${target}`);
        assert_equals(replyValue(await sendWithReply(target, tester, message('EchoLater'), uint32(8))), 8, `EchoLater in ${target}`);
        assert_equals(replyValue(IPC.sendSyncMessage(target, tester, message('EchoSync'), timeout, uint32(9))), 9, `EchoSync in ${target}`);
    }), 'Echo, EchoLater and EchoSync answer with the value sent');

    swiftTesterTest(target => withTesters(target, true, 1, async tester => {
        const values = Array.from({ length: 10 }, (_, index) => 100 + index);
        for (const value of values)
            IPC.sendMessage(target, tester, message('Record'), uint32(value));
        const recorded = await sendWithReply(target, tester, message('TakeRecorded'), []);
        assert_array_equals(uint32Values(recorded?.arguments?.[0]), values, `TakeRecorded after ten Records in ${target}`);
        const empty = await sendWithReply(target, tester, message('TakeRecorded'), []);
        assert_array_equals(uint32Values(empty?.arguments?.[0]), [], `TakeRecorded again in ${target}`);
    }), 'Ten Records are handled in order and TakeRecorded answers with them');

    swiftTesterTest(target => withTesters(target, true, 1, async tester => {
        async function sendToBoth(args)
        {
            takeInvalidMessageString(target);
            const swift = await sendWithReply(target, tester, message('Echo'), args);
            const swiftReason = takeInvalidMessageString(target);
            const cxx = await sendWithReply(target, 0, IPC.messages.IPCTester_AsyncPing.name, args);
            const cxxReason = takeInvalidMessageString(target);
            return { swift, swiftReason, cxx, cxxReason };
        }

        const noBytes = await sendToBoth([]);
        assert_equals(noBytes.swift, null, `the Swift reply to no bytes is cancelled in ${target}`);
        assert_equals(noBytes.cxx, null, `the C++ reply to no bytes is cancelled in ${target}`);
        assert_equals(noBytes.swiftReason, 'the message could not be decoded', `the Swift reason in ${target}`);
        assert_equals(noBytes.cxxReason, '', `C++ gives no reason for a decoding failure in ${target}`);

        // A Mach message is padded to four bytes with zeros, so one byte can decode as a uint32_t, in C++ and Swift alike.
        const oneByte = await sendToBoth([{ type: 'uint8_t', value: 1 }]);
        assert_equals(oneByte.swift === null, oneByte.cxx === null, `Swift and C++ both answer one byte or both cancel, in ${target}`);
        if (oneByte.swift !== null)
            assert_equals(replyValue(oneByte.swift) + 1, replyValue(oneByte.cxx), `Swift and C++ decode one byte as the same value in ${target}`);

        assert_equals(replyValue(await sendWithReply(target, tester, message('Echo'), uint32(3))), 3, `the Swift tester still answers in ${target}`);
        assert_true(syncFlush(target), `IPCTester still answers in ${target}`);
    }), 'An Echo with too few bytes gets what the C++ AsyncPing gets for the same bytes');

    swiftTesterTest(target => withTesters(target, true, 1, async tester => {
        takeInvalidMessageString(target);
        const swift = sendSync(target, tester, message('EchoSync'), []);
        const swiftReason = takeInvalidMessageString(target);
        const cxx = sendSync(target, 0, IPC.messages.IPCTester_SyncPing.name, []);
        const cxxReason = takeInvalidMessageString(target);

        assert_equals(swift, null, `the Swift sync reply to no bytes is cancelled in ${target}`);
        assert_equals(cxx, null, `the C++ sync reply to no bytes is cancelled in ${target}`);
        assert_equals(swiftReason, 'the message could not be decoded', `the Swift reason in ${target}`);
        assert_equals(cxxReason, '', `C++ gives no reason for a decoding failure in ${target}`);
        assert_equals(replyValue(sendSync(target, tester, message('EchoSync'), uint32(3))), 3, `the Swift tester still answers in ${target}`);
        assert_true(syncFlush(target), `IPCTester still answers in ${target}`);
    }), 'An EchoSync with no bytes gets the cancelled sync reply that the C++ SyncPing gets for the same bytes');

    swiftTesterTest(target => withTesters(target, true, 1, async tester => {
        takeInvalidMessageString(target);
        IPC.sendMessage(target, tester, message('FailCheck'), uint32(1));
        assert_equals(replyValue(IPC.sendSyncMessage(target, tester, message('EchoSync'), timeout, uint32(2))), 2, `EchoSync after FailCheck in ${target}`);
        assert_equals(takeInvalidMessageString(target), 'FailCheck always fails its check', `the FailCheck reason in ${target}`);
        assert_equals(await sendWithReply(target, tester, message('FailCheckLater'), uint32(3)), null, `the FailCheckLater reply is cancelled in ${target}`);
        assert_equals(takeInvalidMessageString(target), 'FailCheckLater always fails its check', `the FailCheckLater reason in ${target}`);
    }), 'FailCheck and FailCheckLater are invalid, with the reasons that the testing API reports');

    swiftTesterTest(async target => {
        const tester = createTester(target, true);
        let released = false;
        try {
            assert_true(syncFlush(target), `IPCTester answers in ${target}`);
            const waiting = sendWithReply(target, tester, message('WaitUntilCancelled'), []);
            // An answer to a later message means that the tester has begun to wait.
            assert_equals(replyValue(await sendWithReply(target, tester, message('Echo'), uint32(4))), 4, `Echo while waiting in ${target}`);
            releaseTester(target, tester);
            released = true;
            assert_equals(replyValue(await waiting), true, `WaitUntilCancelled after release in ${target}`);
        } finally {
            if (!released)
                releaseTester(target, tester);
        }
    }, 'Releasing the tester cancels WaitUntilCancelled, which answers true');

    swiftTesterTest(async target => {
        await withTesters(target, true, 1, async tester => {
            assert_equals(replyValue(await sendWithReply(target, tester, message('Gated'), [])), true, `Gated with the preference on in ${target}`);
        });
        await withTesters(target, false, 1, async tester => {
            takeInvalidMessageString(target);
            assert_equals(await sendWithReply(target, tester, message('Gated'), []), null, `the Gated reply with the preference off in ${target}`);
            assert_equals(takeInvalidMessageString(target), 'the message is disabled by its EnabledBy preference', `the Gated reason in ${target}`);
        });
    }, 'Gated answers when its preference is on and is invalid when it is off');

    swiftTesterTest(target => withTesters(target, true, 2, async (first, second) => {
        IPC.sendMessage(target, first, message('Record'), uint32(11));
        IPC.sendMessage(target, second, message('Record'), uint32(21));
        IPC.sendMessage(target, first, message('Record'), uint32(12));
        assert_array_equals(uint32Values((await sendWithReply(target, first, message('TakeRecorded'), []))?.arguments?.[0]), [11, 12], `the first tester's Records in ${target}`);
        assert_array_equals(uint32Values((await sendWithReply(target, second, message('TakeRecorded'), []))?.arguments?.[0]), [21], `the second tester's Records in ${target}`);

        releaseTester(target, second);
        assert_equals(await sendWithReply(target, second, message('Echo'), uint32(5)), null, `Echo to a released tester in ${target}`);
        IPC.sendMessage(target, second, message('Record'), uint32(22));
        assert_equals(replyValue(await sendWithReply(target, first, message('Echo'), uint32(6))), 6, `the first tester after the second's release in ${target}`);
        assert_array_equals(uint32Values((await sendWithReply(target, first, message('TakeRecorded'), []))?.arguments?.[0]), [], `the first tester's Records after the second's release in ${target}`);
    }),'Two testers each get their own messages, and a released one gets none');

    swiftTesterTest(target => withTesters(target, true, 1, async tester => {
        // Not Latin-1, so that both coders take the UTF-16 path, with a surrogate pair; escaped, since the pages name no charset. Second is 1.
        const label = 'Z\u00FCrich \u{1F4CD}';

        const shifted = await shiftPointInBoth(target, tester, point(3, -5, label, 1));
        const swiftPoint = shifted.swift?.arguments?.[0];
        assert_array_equals(pointBytes(swiftPoint, `the Swift reply in ${target}`), pointBytes(shifted.cxx?.arguments?.[0], `the C++ reply in ${target}`), `the Swift and C++ replies' bytes in ${target}`);
        assert_object_equals(decodePoint(swiftPoint), { x: 4, y: -5, label, is8Bit: false, kind: 1 }, `ShiftPoint in ${target}`);

        const ofKindTwo = await shiftPointInBoth(target, tester, point(3, -5, label, 2));
        assert_equals(ofKindTwo.swift, null, `the Swift reply to a point of kind 2 is cancelled in ${target}`);
        assert_equals(ofKindTwo.swiftReason, 'the message could not be decoded', `the Swift reason for a point of kind 2 in ${target}`);
        assert_equals(ofKindTwo.cxx, null, `the C++ reply to a point of kind 2 is cancelled in ${target}`);
    }), 'ShiftPoint answers with the bytes that the C++ IPCTester\'s ShiftSwiftIPCTestPoint answers with, and both refuse a point of a kind that does not exist');

    // Each with how the testing API sends it, which is how the engine holds the string; escaped, since the pages name no charset.
    const labels = [
        { name: 'no label', label: undefined, is8Bit: undefined },
        { name: 'the null string as its label', label: null, is8Bit: undefined },
        { name: 'the empty string as its label', label: '', is8Bit: true },
        { name: 'a Latin-1 label', label: 'Z\u00FCrich', is8Bit: true },
        { name: 'a UTF-16 label', label: 'Z\u00FCrich \u{1F4CD}', is8Bit: false },
        // A lone low surrogate first and a lone high one last, where a coder that pairs them up has nothing to pair.
        { name: 'a UTF-16 label with unpaired surrogates', label: '\uDCCDZ\u00FCrich\uD83D', is8Bit: false },
        // The engine keeps a substring 16-bit when it is long enough to share the characters of the 16-bit string it is from.
        { name: 'a 16-bit label of Latin-1 characters', label: '\u0100Z\u00FCrich, Schweiz'.substring(1), is8Bit: false },
    ];

    for (const { name, label, is8Bit } of labels) {
        swiftTesterTest(target => withTesters(target, true, 1, async tester => {
            const shifted = await shiftPointInBoth(target, tester, point(3, -5, label, 1));
            assert_equals(shifted.swiftReason, '', `the Swift tester takes the point in ${target}`);
            const swiftPoint = shifted.swift?.arguments?.[0];
            // The C++ coder keeps a String as it was sent, so the same bytes mean that the Swift coder does too.
            assert_array_equals(pointBytes(swiftPoint, `the Swift reply in ${target}`), pointBytes(shifted.cxx?.arguments?.[0], `the C++ reply in ${target}`), `the Swift and C++ replies' bytes in ${target}`);
            // Shows that the label went out as this case means it to, and that neither coder changed it.
            assert_object_equals(decodePoint(swiftPoint), { x: 4, y: -5, label, is8Bit, kind: 1 }, `ShiftPoint in ${target}`);
        }), `ShiftPoint answers with the bytes that the C++ IPCTester's ShiftSwiftIPCTestPoint answers with for a point with ${name}`);
    }
}
