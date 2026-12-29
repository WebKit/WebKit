# Debugger-Mutator Communication Protocol

**ExecutionHandler Thread Synchronization in WebAssembly Debugging**

This document describes the thread communication protocol used in `WasmExecutionHandler.cpp` to coordinate between the debugger thread (LLDB commands) and mutator threads (WebAssembly execution), along with VMManager coordination for stop-the-world operations.

---

## Thread Actors

### 1. **Debugger Thread**

- Runs on the debug server's WorkQueue thread
- Processes LLDB commands: continue, step, interrupt, thread selection
- Initiates debugging operations
- Thread ID: `m_debugServerThreadId`

### 2. **Mutator Thread(s)**

- Runs WebAssembly bytecode execution
- One per VM (main thread + worker threads)
- Responds to debugging commands
- Thread ID: `VM::ownerThread()->uid()`

### 3. **VMManager** (Coordinator)

- Singleton managing all VMs in the process
- Implements stop-the-world coordination
- Calls `wasmDebuggerOnStop()` and `wasmDebuggerOnResume()` callbacks
- Ensures all VMs stopped before debugger accesses state

---

## Synchronization Primitives

### Key State Variables

```cpp
m_debuggeeContinue            // Debugger signals debuggee to continue
m_debuggerContinue            // Debuggee signals debugger: resume done, or stop

m_debuggerState               // Current debugger operation state
m_debuggee                    // VM being debugged; set when a VM requests a stop or is selected, cleared when every VM resumes
m_codeIsStopped               // A VM is parked in stopCode(); its stop reply, if any, has been sent
m_awaitingResumeNotification  // Resume barrier flag; also wakes the debugger after the resume
```

### Debugger States

```cpp
enum class DebuggerState {
    Replied,              // Idle, ready for next command
    InterruptRequested,   // Async interrupt in progress
    ResetRequested,       // Stop for reset(), without a stop reply
    ContinueRequested,    // Resume all VMs (only the debuggee after Hc<thread>)
    StepRequested,        // Single-step with breakpoints
    SwitchRequested       // VM context switch
};
```

---

## Protocol Flow Diagrams

### 1. **Continue Operation** (Resume All VMs)

```
Debugger Thread                             Debuggee Thread                                           Other Thread(s)
==================       ==========================================================================================================================
                                      ExecutionHandler::stopCode()                            VMManager::notifyVMStop()
                                   ┌──>├─ wait(debuggeeCV)                           ┌────────>├─ wait(worldCV)
resumeImpl()                       │   │                                             │         └─ Other VMs exiting notifyVMStop()
  ├─ Set state = ContinueRequested │   │                                             │
  ├─ notifyOne(debuggeeCV) ────────┘   │                                             │
  ├─ wait(debuggerCV) <──┐             │                                             │
  │                      │             │                                             │
  │                      │             ├─ Check state -> ContinueRequested           │
  │                      │             ├─ Set m_awaitingResumeNotification = true    │
  │                      │             └─ Return ResumeMode::All                     │
  │                      │                └─ VMManager::resumeAll() ─────────────────┘
  │                      │                    └─ Debuggee VM exiting notifyVMStop()
  │                      │                                                                Some VMs May exit notifyVMStop() early and hit breakpoints
  │                      │                                                                 ├─ stopTheWorld()
  │                      │                                                            ┌───>├─ wait(debuggeeCV) on m_awaitingResumeNotification
  │                      │ Last VM exiting notifyVMStop() ─> wasmDebuggerOnResume()   │    │
  │                      │                                   ├─ handlePostResume()    │    │  
  │                      │                                   ├─ Set m_awaitingResumeNotification = false
  │                      └───────────────────────────────────├─ notifyOne(debuggerCV) │    │  
  │                                                          └─ notifyAll(debuggeeCV) ┘    │ 
  └─ Debugger resumes                                                                      └─ notifyVMStop() and send stop reply to debugger
```

**Key Points:**

- Debugger waits for **post-resume** confirmation to prevent interrupt() race
- `m_awaitingResumeNotification` acts as resume barrier
- VMManager ensures all VMs actually resumed before callback
- Resuming every VM clears `m_debuggee`. A VM that runs alone (a step, or `c` after `Hc<thread>`) stays the debuggee, so an interrupt reports it

---

### 2. **Interrupt Operation** (Async Stop Request)

```
Debugger Thread                                               All Thread(s)
==================         ===========================================================================================
                                                            [Running Wasm]
interrupt()
  ├─ m_codeIsStopped? -> return (a VM is parked, and its stop reply was sent)
  └─ requestStopAllAndWait<InterruptRequested>()
      ├─ Set state = InterruptRequested
      ├─ VMManager::requestStopAll() ─────────────────────> VMTraps fire
      ├─ wait(debuggerCV) <──┐              notifyVMStop()                    notifyVMStop()
      │                      │               ├─ One VM picked as debuggee      └─ Other VMs wait(worldCV)
      │                      │               ├─ On stop callback
      │                      │               ├─ stopCode()
      │                      │               ├─ setStopped()
      │                      │               ├─ Check state -> InterruptRequested
      │                      │               ├─ sendStopReply()
      │                      └───────────────┼─ notifyOne(debuggerCV)
      │                                      └─ wait(debuggeeCV)
      └─ Return
```

**Key Points:**

- **Asynchronous**: Debugger initiates trap via VMManager
- All VMs stopped via trap mechanism (no direct wait/notify initially)
- Once debuggee VM stops, it sends the stop reply and notifies debugger
- Multiple VMs coordinate through VMManager stop-the-world
- An interrupt that arrives while a stop is under way (e.g. a breakpoint hit) joins it and gets that stop's reply. It sends none of its own
- `?` while stopped gets no reply. LLDB sends `?` only when it connects

---

### 3. **Step Operation** (Including Step-Into at a Call or Throw)

```
Debugger Thread                         Mutator Thread (Debuggee)                                  Other Thread(s)
==================       ==========================================================================================================================
                                      ExecutionHandler::stopCode()                            VMManager::notifyVMStop()
                                   ┌──>├─ wait(debuggeeCV)                                      └─ wait(worldCV)
step()                             │   │
  ├─ stepAtBytecode()              │   │
  │   ├─ Set one-time breakpoints  │   │
  │   └─ At a call or throw, set the step-into event
  ├─ Set state = StepRequested     │   │
  ├─ notifyOne(debuggeeCV) ────────┘   │
  ├─ wait(debuggerCV) <──┐             │
  │                      │             ├─ Check state -> StepRequested
  │                      │             ├─ Set m_awaitingResumeNotification = true
  │                      │             └─ Return ResumeMode::One
  │                      │                └─ VMManager::resumeOne(debuggee)
  │                      │                    └─ Debuggee VM exiting notifyVMStop() (others stay stopped)
  │                      │                        └─ wasmDebuggerOnResume() -> handlePostResume()
  │                      └────────────────────────────├─ notifyOne(debuggerCV)
  └─ Return; keeps reading packets                    ├─ Debuggee VM executes
                                                      ├─ At the call or throw, if the event is set: setStepIntoBreakpointForCall/Throw()
                                                      │   └─ Take the event, set a breakpoint at the callee entry or exception handler
                                                      ├─ Hits one-time breakpoint
                                                      └─ stopTheWorld()
                                                          └─ notifyVMStop()
                                                              └─ stopCode()
                                                                  ├─ setStopped()
                                                                  ├─ Check state -> StepRequested
                                                                  ├─ sendStopReply()
                                                                  ├─ Clear the step-into event
                                                                  └─ wait(debuggeeCV)
```

**Key Points:**

- One-time breakpoints set before resume: the next instruction, or the caller for a return or a tail call
- At a call or throw, the step-into hook adds a breakpoint at the callee entry or exception handler while the debuggee runs. A throw has no breakpoint until then
- Only debuggee VM runs (RunOne mode), even when a throw has no breakpoint yet
- All other VMs remain stopped
- `step()` waits for the resume, not the stop, so a step that never finishes can't block Ctrl-C or detach
- Breakpoint hit triggers another stop-the-world, whose `stopCode()` sends the stop reply
- Every stop that parks the debuggee clears the step-into event. A stop before the call or throw, such as a `call_indirect` trap, ends the step there, and a later call or throw doesn't act on the event

---

### 4. **VM Context Switch**

```
Debugger Thread                    Old Mutator Thread (Old Debuggee)       New Mutator Thread (New Debuggee)            Other Thread(s)
==================           ========================================    ==================================        ========================
                               ExecutionHandler::stopCode()               VMManager::notifyVMStop()                 VMManager::notifyVMStop()
                          ┌─────>├─ wait(debuggeeCV)                    ┌──>├─ wait(worldCV)                         └─ wait(worldCV)
switchTarget(threadId)    │      │                                      │   │
  ├─ m_debuggee = newDebuggee    │                                      │   │
  ├─ Set state = SwitchRequested │                                      │   │
  ├─ notifyOne(debuggeeCV)┘      │                                      │   │
  ├─ wait(debuggerCV) <────┐     │                                      │   │
  │                        │     ├─ Check state -> SwitchRequested      │   │
  │                        │     └─ Return ResumeMode::Switch           │   │
  │                        │         └─ VMManager switch context ───────┘   │
  │                        │             └─ wait(worldCV)                   │
  │                        │                                                └─ wasmDebuggerOnStop()
  │                        │                                                    └─ handleStopTheWorld() -> stopCode()
  │                        │                                                        ├─ setStopped()
  │                        │                                                        ├─ Check state -> SwitchRequested
  │                        └────────────────────────────────────────────────────────┼─ notifyOne(debuggerCV)
  │                                                                                 └─ wait(debuggeeCV)
  └── Return; Hc<thread> replies OK
```

**Key Points:**

- Switch debuggee between VMs
- VMManager coordinates transition
