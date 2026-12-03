/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#if ENABLE(LIB_JSC_TOOLS)

#include "MyaFormat.h"
#include "MyaHistory.h"
#include "MyaLexer.h"
#include "MyaReadline.h"
#include "MyaSession.h"
#include <JavaScriptCore/CorpseAddress.h>
#include <JavaScriptCore/CorpseClient.h>
#include <JavaScriptCore/CorpseRegion.h>
#include <JavaScriptCore/CorpseSnapshot.h>
#include <JavaScriptCore/CorpseThread.h>
#include <algorithm>
#include <ctype.h>
#include <limits.h>
#include <span>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <wtf/ASCIICType.h>
#include <wtf/Assertions.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Vector.h>
#include <wtf/text/ASCIILiteral.h>
#include <wtf/text/CString.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace Mya {

using JSC::Corpse::Address;
using JSC::Corpse::Snapshot;
using JSC::Corpse::Thread;

class Shell {
public:
    int run(int argc, char** argv)
    {
        JSC::Corpse::Client::setName("mya"_s);
        auto action = parseArguments(argc, argv);
        switch (action) {
        case ContinuationAction::Continue:
            m_session.history().open();
            runInteractive();
            return 0;
        case ContinuationAction::Exit:
            return 0;
        case ContinuationAction::Error:
            return 1;
        }
        RELEASE_ASSERT_NOT_REACHED();
        return 1;
    }

private:
    static constexpr const char* prompt = ">>> ";

    static void printUsage(FILE* out)
    {
        fputs("Mya (MY-uh /ˈmaɪə/) - MemorY Analyzer\n", out);
        fputs("Usage:\n", out);
        fputs("  mya [--pid|-p <pid>]\n", out);
        fputs("  mya [--help|-h [<command>]]\n", out);
        fputs("Commands:\n", out);
        fputs("  attach [--pid|-p] <pid>   Set the target PID and attach\n", out);
        fputs("  detach                    Detach from the current PID\n", out);
        fputs("  status (st)               Show whether mya is attached\n", out);
        fputs("  snapshot (sn, snap) ...   Capture and manage snapshots\n", out);
        fputs("  thread (th) ...           Inspect the threads in a snapshot\n", out);
        fputs("  p[/x] &<symbol>           Print a symbol's address, /x for hex\n", out);
        fputs("  history (hi, hist) ...    Show and manage the command history\n", out);
        fputs("  help [<command>]          Show this help, or help for <command>\n", out);
        fputs("  quit (q, exit)            Exit mya\n", out);
        fputs("\n", out);
        fputs("  Use `help snapshot`, `help thread` or `help history` for their subcommands.\n", out);
        fputs("\n", out);
    }

    static void printThreadUsage(FILE* out)
    {
        fputs("thread - inspect the threads captured in a snapshot\n", out);
        fputs("  thread list (li)          List the threads in the snapshot in use\n", out);
        fputs("\n", out);
        fputs("  `thread` may be abbreviated as `th`, and lists by default.\n", out);
        fputs("  Threads are read from the snapshot in use; see `help snapshot`.\n", out);
        fputs("\n", out);
    }

    static void printSnapshotUsage(FILE* out)
    {
        fputs("snapshot - capture and manage snapshots of a process\n", out);
        fputs("  snapshot                  Capture a snapshot of the current process\n", out);
        fputs("  snapshot --pid|-p <pid>   Attach to <pid> and capture a snapshot of it\n", out);
        fputs("  snapshot <n>              Switch to using snapshot <n>\n", out);
        fputs("  snapshot list (li)        List captured snapshots (* marks the one in use)\n", out);
        fputs("  snapshot info (inf) <n>   Show details of snapshot <n>\n", out);
        fputs("  snapshot delete (del) <n> Delete snapshot <n>\n", out);
        fputs("  snapshot diff <a> <b>     Diff snapshot <a> against snapshot <b>\n", out);
        fputs("\n", out);
        fputs("  `snapshot` may be abbreviated as `sn` or `snap`.\n", out);
        fputs("  Capturing a snapshot switches to using it.\n", out);
        fputs("\n", out);
    }

    static void printHistoryUsage(FILE* out)
    {
        fputs("history - show and manage the command history\n", out);
        fputs("  history                   List the command history\n", out);
        fputs("  history clear [<n>]       Clear the history, or its <n> oldest entries\n", out);
        fputs("  history size [<n>]        Show or set the max entries kept\n", out);
        fputs("  !<n>                      Replay history entry <n>\n", out);
        fputs("  !!                        Replay the previous command\n", out);
        fputs("\n", out);
        fputs("  `history` may be abbreviated as `hi` or `hist`.\n", out);
        fprintf(out, "  Command history is kept (defaults up to %u entries) in ~/%s/%s.\n",
            History::defaultMaxEntries, History::directoryName, History::fileName);
#if HAVE(READLINE)
        fputs("  It is navigable with the Up/Down arrows and Ctrl-R reverse search.\n", out);
#endif
        fputs("\n", out);
    }

    // Dispatches `help [<command>]`. `lex` is positioned after the "help" word.
    static bool handleHelp(Lexer lex)
    {
        if (lex.atEnd()) {
            printUsage(stdout);
            return true;
        }
        std::string_view topic = lex.nextToken();
        if (topic == "sn" || topic == "snap" || topic == "snapshot") {
            printSnapshotUsage(stdout);
            return true;
        }
        if (topic == "hi" || topic == "hist" || topic == "history") {
            printHistoryUsage(stdout);
            return true;
        }
        if (topic == "th" || topic == "thread") {
            printThreadUsage(stdout);
            return true;
        }
        fprintf(stderr, "mya: No help for '%.*s'\n", static_cast<int>(topic.length()), topic.data());
        return false;
    }

    enum class ContinuationAction { Continue, Exit, Error };
    ContinuationAction parseArguments(int argc, char** argv)
    {
        // Help is answered before anything else is acted on, so that asking for it
        // never attaches to a process or takes a snapshot along the way.
        for (int i = 1; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg != "--help" && arg != "-h")
                continue;
            if (i + 1 >= argc) {
                printUsage(stdout);
                return ContinuationAction::Exit;
            }
            Lexer lex(argv[i + 1]);
            return handleHelp(lex) ? ContinuationAction::Exit : ContinuationAction::Error;
        }

        for (int i = 1; i < argc; ++i) {
            const char* argText = argv[i];
            std::string_view arg = argText;
            const char* pidText = nullptr;
            if (arg == "--pid" || arg == "-p") {
                if (i + 1 >= argc) {
                    fprintf(stderr, "mya: %s requires an argument\n", argText);
                    return ContinuationAction::Error;
                }
                pidText = argv[++i];
            } else if (arg.starts_with("--pid="))
                pidText = argText + 6;
            else if (arg.starts_with("-p") && arg.size() > 2)
                pidText = argText + 2; // "-p12345"
            else {
                fprintf(stderr, "mya: Unknown option '%s'\n", argText);
                return ContinuationAction::Error;
            }

            pid_t pid = -1;
            Lexer lex(pidText);
            if (!lex.consumePID(pid) || !lex.atEnd()) {
                fprintf(stderr, "mya: Invalid PID '%s'\n", pidText);
                return ContinuationAction::Error;
            }

            m_session.attachAndSnapshot(pid);
        }
        return ContinuationAction::Continue;
    }

    void listSnapshots()
    {
        auto& snapshots = m_session.snapshots();
        if (snapshots.isEmpty()) {
            fputs("No snapshots.\n", stdout);
            return;
        }
        for (Snapshot* snapshot = snapshots.head(); snapshot; snapshot = snapshot->next()) {
            // Mark the snapshot currently in use.
            const char* marker = snapshot->id() == m_session.currentSnapshotID() ? "*" : " ";
            printf("%s #%u: pid %d\n", marker, snapshot->id(), static_cast<int>(snapshot->process()->pid()));
        }
    }

    void snapshotInfo(unsigned id)
    {
        Snapshot* snapshot = m_session.snapshotById(id);
        if (!snapshot) {
            fprintf(stderr, "mya: No snapshot #%u\n", id);
            return;
        }
        printf("Snapshot #%u: pid %d, corpse %s\n", id,
            static_cast<int>(snapshot->process()->pid()), snapshot->isValid() ? "valid" : "invalid");
    }

    void snapshotDelete(unsigned id)
    {
        if (!m_session.deleteSnapshot(id)) {
            fprintf(stderr, "mya: No snapshot #%u\n", id);
            return;
        }
        printf("Deleted Snapshot #%u.\n", id);
    }

    void snapshotDiff(unsigned a, unsigned b)
    {
        if (!m_session.snapshotById(a)) {
            fprintf(stderr, "mya: No snapshot #%u\n", a);
            return;
        }
        if (!m_session.snapshotById(b)) {
            fprintf(stderr, "mya: No snapshot #%u\n", b);
            return;
        }
        printf("Snapshot diff #%u vs #%u is not implemented yet.\n", a, b);
    }

    // `lex` is positioned after the "snapshot" command word.
    void handleSnapshot(Lexer lex)
    {
        if (lex.atEnd()) {
            m_session.captureSnapshot();
            return;
        }
        // A bare number switches to that snapshot e.g. "snapshot 3".
        if (isASCIIDigit(static_cast<unsigned char>(lex.peek()))) {
            unsigned number = 0;
            if (!lex.consumeUint32(number) || !lex.atEnd()) {
                fputs("Usage: snapshot <n>\n", stderr);
                return;
            }
            m_session.useSnapshot(number);
            return;
        }
        if (lex.consumeToken("--pid") || lex.consumeToken("-p")) {
            pid_t pid = -1;
            if (!lex.consumePID(pid) || !lex.atEnd()) {
                fputs("Usage: snapshot [--pid|-p] <pid>\n", stderr);
                return;
            }
            m_session.attachAndSnapshot(pid);
            return;
        }
        if (lex.consumeToken("li") || lex.consumeToken("list")) {
            listSnapshots();
            return;
        }
        if (lex.consumeToken("inf") || lex.consumeToken("info")) {
            unsigned number = 0;
            if (!lex.consumeUint32(number) || !lex.atEnd()) {
                fputs("Usage: snapshot info <n>\n", stderr);
                return;
            }
            snapshotInfo(number);
            return;
        }
        if (lex.consumeToken("del") || lex.consumeToken("delete")) {
            unsigned number = 0;
            if (!lex.consumeUint32(number) || !lex.atEnd()) {
                fputs("Usage: snapshot delete <n>\n", stderr);
                return;
            }
            snapshotDelete(number);
            return;
        }
        if (lex.consumeToken("diff")) {
            unsigned a = 0;
            unsigned b = 0;
            if (!lex.consumeUint32(a) || !lex.consumeUint32(b) || !lex.atEnd()) {
                fputs("Usage: snapshot diff <a> <b>\n", stderr);
                return;
            }
            snapshotDiff(a, b);
            return;
        }
        std::string_view token = lex.nextToken();
        fprintf(stderr, "mya: Unknown snapshot subcommand '%.*s'\n",
            static_cast<int>(token.length()), token.data());
    }

    // Lists the threads captured in the snapshot currently in use.
    void listThreads()
    {
        Snapshot* snapshot = m_session.snapshotInUseOrReport();
        if (!snapshot)
            return;

        const Vector<Thread>& threads = snapshot->threads();
        if (threads.isEmpty()) {
            fputs("No threads.\n", stdout);
            return;
        }

        printf("Threads in snapshot #%u (pid %d):\n", snapshot->id(), static_cast<int>(snapshot->process()->pid()));

        // Build the rows as text first so each column can be sized to its widest entry.
        static constexpr size_t columnCount = 12;
        static const char* const headings[columnCount] = {
            "INDEX", "TID", "STATE", "USER(ms)", "SYS(ms)", "SP", "STACK", "SIZE",
            "PAGES", "RESIDENT", "DIRTY", "NAME"
        };
        static const bool rightAligned[columnCount] = {
            true, false, false, true, true, false, false, true, true, true, true, false
        };

        struct Row {
            std::string cells[columnCount];
        };
        Vector<Row> rows;
        rows.reserveCapacity(threads.size());

        char buffer[64];
        for (size_t i = 0; i < threads.size(); ++i) {
            const Thread& thread = threads[i];
            Row row;

            SAFE_SPRINTF(std::span { buffer }, "%zu", i + 1);
            row.cells[0] = buffer;
            SAFE_SPRINTF(std::span { buffer }, "0x%llx", static_cast<unsigned long long>(thread.id()));
            row.cells[1] = buffer;
            row.cells[2] = thread.runStateDescription();
            SAFE_SPRINTF(std::span { buffer }, "%.3f", thread.userTimeUsec() / 1000.0);
            row.cells[3] = buffer;
            SAFE_SPRINTF(std::span { buffer }, "%.3f", thread.systemTimeUsec() / 1000.0);
            row.cells[4] = buffer;
            if (thread.stackPointer()) {
                SAFE_SPRINTF(std::span { buffer }, "0x%llx",
                    static_cast<unsigned long long>(thread.stackPointer().primitive()));
                row.cells[5] = buffer;
            } else
                row.cells[5] = "-";
            if (thread.hasStack()) {
                const auto& stack = thread.stackRegion();
                SAFE_SPRINTF(std::span { buffer }, "0x%llx-0x%llx",
                    static_cast<unsigned long long>(stack.base().primitive()),
                    static_cast<unsigned long long>(stack.end().primitive()));
                row.cells[6] = buffer;
                formatByteSize(stack.size(), std::span { buffer });
                row.cells[7] = buffer;
                SAFE_SPRINTF(std::span { buffer }, "%llu",
                    static_cast<unsigned long long>(stack.pageCount()));
                row.cells[8] = buffer;
                SAFE_SPRINTF(std::span { buffer }, "%llu",
                    static_cast<unsigned long long>(stack.residentPageCount()));
                row.cells[9] = buffer;
                SAFE_SPRINTF(std::span { buffer }, "%llu",
                    static_cast<unsigned long long>(stack.dirtyPageCount()));
                row.cells[10] = buffer;
            } else {
                row.cells[6] = "-";
                row.cells[7] = "-";
                row.cells[8] = "-";
                row.cells[9] = "-";
                row.cells[10] = "-";
            }
            row.cells[11] = thread.name().empty() ? "-" : thread.name();

            rows.append(WTF::move(row));
        }

        size_t widths[columnCount];
        for (size_t column = 0; column < columnCount; ++column) {
            widths[column] = strlen(headings[column]);
            for (const Row& row : rows)
                widths[column] = std::max(widths[column], row.cells[column].length());
        }

        auto printRow = [&](auto&& cellAt) {
            fputs("  ", stdout);
            for (size_t column = 0; column < columnCount; ++column) {
                if (column)
                    fputs("  ", stdout);
                const char* text = cellAt(column);
                // The last column needs no padding, which also avoids trailing
                // whitespace on every line.
                if (column == columnCount - 1)
                    fputs(text, stdout);
                else if (rightAligned[column])
                    printf("%*s", static_cast<int>(widths[column]), text);
                else
                    printf("%-*s", static_cast<int>(widths[column]), text);
            }
            putchar('\n');
        };

        printRow([&](size_t column) { return headings[column]; });
        for (const Row& row : rows)
            printRow([&](size_t column) { return row.cells[column].c_str(); });
    }

    // Dispatches the `thread ...` subcommands. `lex` is positioned after the
    // "thread" command word.
    void handleThread(Lexer lex)
    {
        // Listing is the default, so a bare `thread` lists too.
        if (lex.atEnd() || lex.consumeToken("li") || lex.consumeToken("list")) {
            if (!lex.atEnd()) {
                fputs("Usage: thread list\n", stderr);
                return;
            }
            listThreads();
            return;
        }
        std::string_view token = lex.nextToken();
        fprintf(stderr, "mya: Unknown thread subcommand '%.*s'\n",
            static_cast<int>(token.length()), token.data());
    }

    // Dispatches `p[/<format>] <expression>`. The only expression understood so
    // far is `&<symbol>`, which resolves the symbol in the snapshot in use.
    // `format` is the text after the '/', empty when none was given.
    void handlePrint(std::string_view format, Lexer lex)
    {
        bool hex = false;
        if (!format.empty()) {
            if (format == "x")
                hex = true;
            else if (format != "d") {
                fprintf(stderr, "mya: Unknown print format '%.*s'; use x or d\n",
                    static_cast<int>(format.length()), format.data());
                return;
            }
        }

        Snapshot* snapshot = m_session.snapshotInUseOrReport();
        if (!snapshot)
            return;

        // Taking a symbol's address is all we can do without type information.
        if (!lex.consumeChar('&')) {
            fputs("Usage: p[/x] &<symbol>\n", stderr);
            return;
        }
        std::string_view token = lex.nextToken();
        if (token.empty() || !lex.atEnd()) {
            fputs("Usage: p[/x] &<symbol>\n", stderr);
            return;
        }

        UTF8CString name = UTF8CString::fromUTF8(std::span { token });
        Address address = snapshot->symbol(name.legacyCStringPointer());
        if (!address) {
            SAFE_FPRINTF(stderr, "mya: No symbol '%s' in snapshot #%u\n", name, snapshot->id());
            return;
        }
        if (hex)
            SAFE_PRINTF("&%s = 0x%llx\n", name, static_cast<unsigned long long>(address.primitive()));
        else
            SAFE_PRINTF("&%s = %llu\n", name, static_cast<unsigned long long>(address.primitive()));
    }

    // Prompts for confirmation before quitting. Enter (empty) defaults to yes.
    bool confirmQuit()
    {
        for (;;) {
            std::string response;
#if HAVE(READLINE)
            char* input = readline("Really quit? [Y/n] ");
            if (!input) {
                putchar('\n');
                return true; // EOF: treat as yes.
            }
            response = input;
            free(input);
#else
            fputs("Really quit? [Y/n] ", stdout);
            fflush(stdout);
            char buffer[64];
            if (!fgets(buffer, sizeof(buffer), stdin)) {
                putchar('\n');
                return true; // EOF: treat as yes.
            }
            // Without a newline the answer was longer than the buffer, and the rest
            // would be read as the answer to the next prompt. Discard it.
            if (!std::string_view(buffer).contains('\n')) {
                int discarded = 0;
                while ((discarded = getchar()) != '\n' && discarded != EOF) { }
            }
            response = buffer;
#endif
            size_t start = 0;
            while (start < response.size() && isASCIIWhitespace(static_cast<unsigned char>(response[start])))
                ++start;
            size_t stop = response.size();
            while (stop > start && isASCIIWhitespace(static_cast<unsigned char>(response[stop - 1])))
                --stop;
            response = response.substr(start, stop - start);

            if (response.empty() || response[0] == 'y' || response[0] == 'Y')
                return true;
            if (response[0] == 'n' || response[0] == 'N')
                return false;
            fputs("Please answer 'y' or 'n'.\n", stdout);
        }
    }

    void printStatus()
    {
        if (auto* process = m_session.currentProcess())
            printf("Attached to pid %d\n", static_cast<int>(process->pid()));
        else
            fputs("Not attached to any process.\n", stdout);

        if (Snapshot* snapshot = m_session.snapshotById(m_session.currentSnapshotID()))
            printf("Using snapshot %u of pid %d\n", snapshot->id(), static_cast<int>(snapshot->process()->pid()));
        else
            fputs("No snapshot in use.\n", stdout);
    }

    // Dispatches the `history ...` subcommands. `lex` is positioned after the
    // "history" command word.
    void handleHistory(Lexer lex)
    {
        if (lex.atEnd()) {
            m_session.history().print();
            return;
        }
        if (lex.consumeToken("clear")) {
            unsigned count = UINT_MAX; // Default to  "all".
            if (!lex.atEnd()) {
                unsigned parsed = 0;
                if (!lex.consumeUint32(parsed) || !lex.atEnd()) {
                    fputs("Usage: history clear [<n>]\n", stderr);
                    return;
                }
                count = parsed;
            }
            m_session.history().clear(count);
            return;
        }
        if (lex.consumeToken("size")) {
            if (lex.atEnd()) {
                m_session.history().printSize();
                return;
            }
            unsigned capacity = 0;
            if (!lex.consumeUint32(capacity) || !lex.atEnd()) {
                fputs("Usage: history size [<n>]\n", stderr);
                return;
            }
            m_session.history().setMaxSize(capacity);
            return;
        }
        std::string_view token = lex.nextToken();
        fprintf(stderr, "mya: Unknown history subcommand '%.*s'\n",
            static_cast<int>(token.length()), token.data());
    }

    // Resolves a history reference ("!!" or "!<n>") to a stored command and
    // replays it. `lex` is positioned after the leading '!'; `line` is the whole
    // input, used for error reporting.
    void replayHistory(const char* line, Lexer lex)
    {
        std::string command;
        if (lex.consumeChar('!') && lex.atEnd()) {
            if (m_session.history().entries().empty()) {
                fputs("mya: No commands in history\n", stderr);
                return;
            }
            command = m_session.history().entries().back();
        } else {
            unsigned index = 0;
            if (!lex.consumeUint32(index) || !lex.atEnd() || index > m_session.history().entries().size()) {
                fprintf(stderr, "mya: %s: event not found\n", line);
                return;
            }
            if (!index) {
                fprintf(stderr, "mya: %s: invalid history entry\n", line);
                return;
            }
            command = m_session.history().entries()[index - 1];
        }
        // Echo the resolved command, then run it as if it had been typed. The
        // replayed command records itself; the "!" reference is not recorded.
        printf("%s\n", command.c_str());
        handleLine(command.c_str());
    }

    void handleLine(const char* line)
    {
        Lexer lex(line);
        if (lex.atEnd())
            return; // Blank line: not a command, not an error.

        // History replay ("!!" / "!<n>") is expanded before command dispatch.
        if (lex.consumeChar('!'))
            return replayHistory(line, lex);

        std::string_view word = lex.nextToken();
        // `p` takes an lldb-style format suffix, as in "p/x", so the command and
        // its format arrive as one token.
        std::string_view command = word;
        std::string_view format;
        if (size_t slash = word.find('/'); slash != std::string_view::npos) {
            command = word.substr(0, slash);
            format = word.substr(slash + 1);
        }

        auto is = [&](const char* name) {
            return word == name;
        };

        if (is("help")) {
            handleHelp(lex);
            return;
        }
        if (is("q") || is("quit") || is("exit")) {
            m_session.setIsQuitting(confirmQuit());
            return;
        }
        if (is("st") || is("status")) {
            m_session.history().record(line);
            printStatus();
            return;
        }
        if (is("hi") || is("hist") || is("history")) {
            // A bare `history` only lists the history. Recording it would make
            // the last entry of every listing be the command that asked for it.
            if (!lex.atEnd())
                m_session.history().record(line);
            handleHistory(lex);
            return;
        }
        if (is("detach")) {
            m_session.history().record(line);
            m_session.detach();
            return;
        }
        if (is("attach")) {
            m_session.history().record(line);
            // Optional "--pid"/"-p" before the number: "attach --pid 42" == "attach 42".
            if (!lex.consumeToken("--pid"))
                lex.consumeToken("-p");
            pid_t pid = -1;
            if (!lex.consumePID(pid) || !lex.atEnd()) {
                fputs("Usage: attach [--pid|-p] <pid>\n", stderr);
                return;
            }
            m_session.attach(pid);
            return;
        }
        if (is("sn") || is("snap") || is("snapshot")) {
            m_session.history().record(line);
            handleSnapshot(lex);
            return;
        }
        if (is("th") || is("thread")) {
            m_session.history().record(line);
            handleThread(lex);
            return;
        }
        if (command == "p" || command == "print") {
            m_session.history().record(line);
            handlePrint(format, lex);
            return;
        }

        m_session.history().record(line);
        fprintf(stderr, "mya: Unknown command '%.*s'\n", static_cast<int>(word.length()), word.data());
    }

    void runInteractive()
    {
#if HAVE(READLINE)
        for (;;) {
            char* line = readline(prompt);
            if (!line) {
                putchar('\n');
                break;
            }
            handleLine(line);
            free(line);
            if (m_session.isQuitting())
                break;
        }
#else
        char line[4096];
        fputs(prompt, stdout);
        fflush(stdout);
        while (fgets(line, sizeof(line), stdin)) {
            line[strcspn(line, "\n")] = '\0';
            handleLine(line);
            if (m_session.isQuitting())
                break;
            fputs(prompt, stdout);
            fflush(stdout);
        }
        putchar('\n');
#endif
        m_session.cleanup(); // About to quit.
    }

    Session m_session;
};

} // namespace Mya

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

#endif // ENABLE(LIB_JSC_TOOLS)

int main(int argc, char** argv)
{
#if ENABLE(LIB_JSC_TOOLS)
    return Mya::Shell().run(argc, argv);
#else
    UNUSED_PARAM(argc);
    UNUSED_PARAM(argv);
    SAFE_PRINTF("Not supported platform for mya\n");
    return 1;
#endif // ENABLE(LIB_JSC_TOOLS)
}
