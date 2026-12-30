#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Inspect the current Duo test process without restarting it."""
import argparse
import json
from pathlib import Path
import subprocess
import time

from test_duo import DEVICE, ROOT, wait_for_log


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--fixed-probe", action="store_true", help="Try and immediately release fixed native VM reservations without overwriting mappings")
    parser.add_argument("--no-regions", action="store_true")
    parser.add_argument("--backtrace", action="store_true", help="Capture all native thread stacks instead of executing memory probes")
    args = parser.parse_args()
    folder = args.folder.resolve()
    pid = json.loads((folder / "launch.json").read_text())["result"]["process"]["processIdentifier"]
    log = folder / "lldb-memory.log"
    with log.open("w") as output:
        debugger = subprocess.Popen(["xcrun", "lldb", "--no-lldbinit", str(MAST / "build/ios/Payload/Mast.app/Mast")],
                                    stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT, text=True)

        def send(command):
            debugger.stdin.write(command + "\n")
            debugger.stdin.flush()

        attached = False
        try:
            send("settings set use-color false")
            send("settings set show-statusline false")
            send("device select " + DEVICE)
            time.sleep(3)
            send(f"device process attach -p {pid}")
            wait_for_log(log, f"Process {pid} stopped", debugger, 30)
            attached = True
            if args.backtrace:
                send("thread backtrace all --count 18")
            else:
                send("expression -l objective-c++ -- (unsigned long)os_proc_available_memory()")
            if not args.no_regions and not args.backtrace:
                send("memory region --all")
            if args.fixed_probe:
                send('expression -l objective-c++ -- void *$probe_self_symbol = ((void *(*)(void *, const char *))dlsym)((void *)-2, "mach_task_self_")')
                send('expression -l objective-c++ -- unsigned int $probe_task = $probe_self_symbol ? *(unsigned int *)$probe_self_symbol : 0')
                send('expression -l objective-c++ -- $probe_task')
                for size in (8, 12, 16):
                    send(f"expression -l objective-c++ -- unsigned long long $probe_at_{size} = 0x7800000000ULL")
                    send(f"expression -l objective-c++ -- int $probe_status_{size} = ((int (*)(unsigned int, unsigned long long *, unsigned long long, int))mach_vm_allocate)($probe_task, &$probe_at_{size}, {size}ULL * 1073741824ULL, 0)")
                    send(f"expression -l objective-c++ -- $probe_status_{size}")
                    send(f"expression -l objective-c++ -- $probe_status_{size} == 0 ? ((int (*)(unsigned int, unsigned long long, unsigned long long))mach_vm_deallocate)($probe_task, $probe_at_{size}, {size}ULL * 1073741824ULL) : -1")
            send('script print("MAST_SNAPSHOT_COMPLETE")')
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                if "\nMAST_SNAPSHOT_COMPLETE\n" in log.read_text(errors="replace"):
                    break
                time.sleep(0.25)
            else:
                raise TimeoutError(f"Memory inspection timed out; see {log}")
        finally:
            if debugger.poll() is None:
                if attached:
                    send("process detach")
                send("quit")
                try:
                    debugger.wait(10)
                except subprocess.TimeoutExpired:
                    debugger.terminate()
    if args.fixed_probe and "error:" in log.read_text(errors="replace"):
        raise RuntimeError(f"The debugger could not execute the native VM probe; see {log}")
    print(log)


if __name__ == "__main__":
    main()
