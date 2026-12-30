# SPDX-License-Identifier: AGPL-3.0-only
"""Answer Mast's documented developer-debugger protocol; invoked inside LLDB.

This follows upstream ios/app/debugger.js. It only handles Mast's brk #0xf00d
requests, and stops on every other breakpoint or exception.
"""
import lldb
import struct
import time


def watch_fault(debugger, process, result):
    # Mach EXC_BAD_ACCESS must reach the app so its SIGBUS alignment repair
    # can run. The helper configures ignored-exceptions before attaching.
    # fault_value is only called for the native fault that repair cannot handle.
    target = debugger.GetSelectedTarget()
    debugger.HandleCommand("process handle SIGBUS -s false -n false -p true")
    debugger.HandleCommand("process handle SIGSEGV -s false -n false -p true")
    breakpoint = target.BreakpointCreateByName("fault_value")
    if not breakpoint.GetNumLocations():
        result.SetError("The app does not contain Mast's native fault diagnostics")
        return
    error = process.Continue()
    if error.Fail() or process.GetState() == lldb.eStateExited:
        result.SetError(f"Process ended before native fault diagnostics: {error}")
        return
    for thread in process:
        if thread.GetStopReason() != lldb.eStopReasonBreakpoint or thread.GetStopReasonDataAtIndex(0) != breakpoint.GetID():
            continue
        debugger.HandleCommand(f"thread select {thread.GetIndexID()}")
        debugger.HandleCommand("register read")
        debugger.HandleCommand("memory region $x1")
        debugger.HandleCommand("thread backtrace --count 12")
        breakpoint.SetEnabled(False)
        result.AppendMessage("Mast debug: captured fault; original CPU state follows in Documents/mast.txt after detach")
        return
    # Metal validation assertions and other native signals do not pass through
    # Mast's memory-fault handler. Preserve their actual stacks as well.
    debugger.HandleCommand("thread list")
    debugger.HandleCommand("thread backtrace all -c 16")
    debugger.HandleCommand("register read")
    result.AppendMessage("Mast debug: captured fault outside memory diagnostics; native stacks above")


def enable(debugger, command, result, internal_dict):
    process = debugger.GetSelectedTarget().GetProcess()
    if not process.IsValid():
        result.SetError("Attach to Mast first")
        return
    debugger.SetAsync(False)
    for _ in range(8):
        error = process.Continue()
        if error.Fail():
            result.SetError(str(error))
            return
        stopped = None
        for thread in process:
            frame = thread.GetFrameAtIndex(0)
            pc = frame.GetPC()
            error = lldb.SBError()
            word = process.ReadMemory(pc, 4, error)
            if error.Success() and word == bytes.fromhex("a0013ed4"):
                stopped = frame
                break
        if stopped is None:
            result.SetError("Stopped outside Mast's JIT protocol; inspect the process")
            return
        frame = stopped
        kind = frame.FindRegister("x16").GetValueAsUnsigned()
        size = frame.FindRegister("x1").GetValueAsUnsigned()
        if kind == 0:
            frame.SetPC(frame.GetPC() + 4)
            if "--watch-fault" in command:
                watch_fault(debugger, process, result)
                return
            error = process.Detach()
            if error.Fail():
                result.SetError(str(error))
            else:
                result.AppendMessage("Mast JIT: debugger detached after memory request")
            return
        if kind != 1 or size != 128 * 1024 * 1024:
            result.SetError(f"Unexpected Mast JIT request: {kind}, {size}")
            return
        error = lldb.SBError()
        address = process.AllocateMemory(size, lldb.ePermissionsReadable | lldb.ePermissionsExecutable, error)
        if error.Fail():
            result.SetError(str(error))
            return
        print(f"Mast JIT: preparing {size} bytes at {address:#x}", flush=True)
        started = time.monotonic()
        # A freshly allocated VM mapping is zero-filled. One debugger write
        # per native VM page makes every page private without sending all
        # 128 MiB over the cable. The app reports its actual page size in x3.
        metadata = frame.FindRegister("x3").GetValueAsUnsigned()
        tagged = metadata >> 32 == 0x4d535450
        page = metadata & 0xffffffff if tagged else metadata
        sparse = "--bulk" not in command and tagged and 4096 <= page <= 65536 and page & (page - 1) == 0 and size % page == 0
        if sparse:
            for offset in range(0, size, page):
                written = process.WriteMemory(address + offset, b"\0", error)
                if error.Fail() or written != 1:
                    result.SetError(f"Could not prepare JIT page {offset // page}: {error}")
                    return
                if offset and (offset // page) % 2048 == 0:
                    print(f"Mast JIT: prepared {offset // page}/{size // page} native pages in {time.monotonic() - started:.1f}s", flush=True)
        else:
            written = process.WriteMemory(address, bytes(size), error)
            if error.Fail() or written != size:
                result.SetError(f"Could not prepare JIT memory: {written}/{size}: {error}")
                return
        print(f"Mast JIT: memory ready in {time.monotonic() - started:.1f}s ({'native pages ' + str(page) if sparse else 'bulk'})", flush=True)
        if not frame.FindRegister("x0").SetValueFromCString(hex(address)) or not frame.SetPC(frame.GetPC() + 4):
            result.SetError("Could not return the memory to Mast")
            return
    result.SetError("Too many Mast JIT protocol requests")


def __lldb_init_module(debugger, internal_dict):
    debugger.HandleCommand("command script add -f lldb_jit.enable mast-enable-jit")
