// This worker runs no script, so it stays in its run loop, where it handles the inspector commands that start and stop
// every target for a Timeline capture. CPUProfiler still reports the thread of an idle worker.
