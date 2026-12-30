#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build Mast for iOS using Xcode and its SDK.

The quick core is exclusively for local experiments, as required by Mast.
Release builds must use the Rattle-generated, iOS-adjusted LLVM core instead.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from project_paths import ROOT, MAST


def run(*args, **kwargs):
    print("+", *map(str, args), flush=True)
    return subprocess.run(list(map(str, args)), check=True, cwd=MAST, **kwargs)


def edit_function(text, signature, change):
    start = text.index(signature)
    brace = text.index("{", start)
    level, end = 1, brace + 1
    while level:
        level += (text[end] == "{") - (text[end] == "}")
        end += 1
    old = text[brace + 1:end - 1]
    new = change(old)
    if new == old:
        raise ValueError(f"No change to {signature}")
    return text[:brace + 1] + new + text[end - 1:]


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Expected one occurrence of {old!r}, got {text.count(old)}")
    return text.replace(old, new)


def ios_cpu(folder):
    """The same host hooks as upstream ios/tools/order.py, for quick Rust copies."""
    memory = folder / "memory.rs"
    t = memory.read_text()
    # Aligned accesses use acquire/release; unaligned accesses use a fence.
    for name, store in (("peek", False), ("poke", True)):
        lines = ["\nuse core::sync::atomic::{AtomicU8, AtomicU16, AtomicU32, AtomicU64, Ordering, fence};\nunsafe {\n"]
        for size, bits in ((3, 64), (2, 32), (1, 16), (0, 8)):
            lines.append(("if" if size == 3 else "else if") + f" size == {size} {{\n")
            atom = f"&*(address as *const AtomicU{bits})"
            if store:
                lines.append(f"if address & {bits // 8 - 1} == 0 {{ ({atom}).store(value as u{bits}, Ordering::Release); }}\n")
                lines.append(f"else {{ fence(Ordering::Release); core::ptr::write_unaligned(address as *mut u{bits}, value as u{bits}); }}\n")
            else:
                lines.append(f"if address & {bits // 8 - 1} == 0 {{ return ({atom}).load(Ordering::Acquire) as u64; }}\n")
                lines.append(f"let v = core::ptr::read_unaligned(address as *const u{bits}); fence(Ordering::Acquire); return v as u64;\n")
            lines.append("}\n")
        lines.append("}\n" + ("" if store else "0\n"))
        t = edit_function(t, f"pub fn {name}(", lambda _: "".join(lines))
    memory.write_text(t)
    declarations = '\nextern "C" { fn mast_ios_code_word(at: u64, word: u64); fn mast_ios_code_quad(at: u64, value: u64); fn mast_ios_order(word: u64) -> u64; fn mast_ios_folded(word: u64) -> u64; }\n'
    p = folder / "emit.rs"
    t = replace_once(p.read_text(), "unsafe { store(self.at as usize as *mut u32, word as u32) }", "unsafe { mast_ios_code_word(self.at, word) }")
    p.write_text(t + declarations)
    p = folder / "jit.rs"
    t = edit_function(p.read_text(), "fn set(at:", lambda _: " unsafe { mast_ios_code_quad(at, value) } ")
    t = edit_function(t, "fn put_word(at:", lambda _: " unsafe { mast_ios_code_word(at, word) } ")
    p.write_text(t + declarations)
    p = folder / "translate.rs"
    t = edit_function(p.read_text(), "pub fn patch(at:", lambda _: " unsafe { mast_ios_code_word(at, word) } ")
    t = edit_function(t, "pub fn put(&mut self, word:", lambda b: replace_once(b, "self.c.put(word);", "self.c.put(unsafe { mast_ios_order(word) });"))
    for name in ("access", "through"):
        def folded(body):
            body, count = re.subn(r"folded\((self\.single|self\.c\.last\(\)), word\)", r"unsafe { mast_ios_folded(folded(\1, word)) }", body)
            if not count:
                raise ValueError("Missing folded access")
            return body
        t = edit_function(t, f"pub fn {name}(&mut self, word:", folded)
    t = replace_once(t, "crate::prim::store(site as usize as *mut u32, retarget(word, site, if word >> 24 == 0x58 { here.wrapping_add(4) } else { here }) as u32)", "mast_ios_code_word(site, retarget(word, site, if word >> 24 == 0x58 { here.wrapping_add(4) } else { here }))")
    p.write_text(t + declarations)


def quick_core(out, target, llvm):
    # Import the upstream generators without invoking their command line entry.
    scope = {"__name__": "mast_quick"}
    source = (MAST / "tools/quick.py").read_text()
    exec(compile(source.rsplit("\nmain()", 1)[0], "tools/quick.py", "exec"), scope)
    work = out / "quick"
    work.mkdir(parents=True, exist_ok=True)
    for what in ("cpu", "runtime"):
        folder = work / f"{what}-rs"
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir()
        for p in (MAST / what / "src").glob("*.rt"):
            shutil.copy2(p, folder / (p.stem + ".rs"))
        if what == "cpu":
            run(sys.executable, "cpu/tables.py", MAST / "build/probe.txt", MAST / "build/probe32.txt", MAST / "build/tables.s", folder / "ops.rs")
        scope[what](str(MAST), str(folder))
        if what == "cpu":
            ios_cpu(folder)
        archive = out / f"{what}-quick.a"
        run(Path.home() / ".cargo/bin/rustc", "--target", target, "--edition", "2021", "--crate-type", "staticlib", "-C", "panic=abort", "-C", "opt-level=2", "-C", "codegen-units=4", "-C", "overflow-checks=off", "-A", "warnings", "-o", archive, folder / "lib.rs")
        if what == "cpu":
            exports = out / "cpu.exports"
            exports.write_text("".join("_" + line.split()[0] + "\n" for line in (MAST / "cpu/exports").read_text().splitlines() if line.strip()))
            run("xcrun", "ld", "-r", "-arch", "arm64", "-platform_version", "ios-simulator" if "sim" in target else "ios", "17.4", "27.3", "-exported_symbols_list", exports, "-force_load", archive, "-o", out / "cpu.o")
        else:
            changes = ["mprotect=mast_ios_mprotect", "mincore=mast_ios_mincore", "signal=mast_ios_signal", "getaddrinfo=mast_ios_getaddrinfo", "getnameinfo=mast_ios_getnameinfo", "mast_thread_level=mast_ios_thread_level"]
            changes += [f"posix_spawn_file_actions_{p}=mast_ios_actions_{p if p in ('init','destroy','adddup2') else 'other'}" for p in ("init", "destroy", "adddup2", "addopen", "addinherit_np")]
            changes += [f"{name}=mast_ios_core_{name}" for name in (MAST / "ios/host-api.exports").read_text().splitlines() if name]
            args = [part for change in changes for part in ("--redefine-sym", "_" + change.replace("=", "=_"))]
            run(llvm / "llvm-objcopy", *args, archive, out / "runtime.a")
            run(sys.executable, "ios/tools/state.py", out / "runtime.a")


def rattle_input_errors():
    missing = []
    for crate, entry in (("cpu", "x86_run"), ("runtime", "mast_start")):
        ir = MAST / "build" / crate / "arm64.ll"
        if ir.is_file():
            with ir.open() as lines:
                if any(line.startswith("define ") and f"@{entry}(" in line for line in lines):
                    continue
        missing.append(f"{ir.relative_to(MAST)} (definition of {entry})")
    functions = MAST / "build/cpu/Functions"
    if not functions.is_file():
        missing.append(str(functions.relative_to(MAST)))
    return missing


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm", type=Path, required=True, help="LLVM bin folder, with clang, lld and llvm-objcopy")
    parser.add_argument("--simulator", action="store_true")
    core = parser.add_mutually_exclusive_group()
    core.add_argument("--skip-core", action="store_true")
    core.add_argument("--rattle", action="store_true", help="Compile the generated Rattle CPU and runtime IR for iOS")
    parser.add_argument("--parts", nargs="+", default=["readers", "host", "resources", "copies", "app"])
    args = parser.parse_args()
    if args.simulator:
        parser.error("Simulator support requires a separate output tree; use a physical iPhone for now")
    if args.rattle:
        missing = rattle_input_errors()
        if missing:
            parser.error("Rattle inputs are incomplete: " + ", ".join(missing))
        args.parts = ["core", *(part for part in args.parts if part != "core")]
    llvm = args.llvm.resolve()
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    mac_sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
    out = MAST / "build/ios"
    out.mkdir(parents=True, exist_ok=True)
    # Wrapper supplies Xcode's real system headers while keeping upstream's build layout.
    bins = out / "apple-tools"
    bins.mkdir(exist_ok=True)
    for name in ("clang", "clang++"):
        f = bins / name
        f.write_text(f'#!/bin/sh\nexec "{llvm / name}" -isysroot "{sdk}" -idirafter "{mac_sdk}/usr/include" "$@"\n')
        f.chmod(0o755)
    for name in ("llvm-ar", "llvm-nm", "llvm-objcopy", "llvm-ranlib"):
        (bins / name).unlink(missing_ok=True)
        (bins / name).symlink_to(llvm / name)
    f = bins / "ld64.lld"
    f.write_text(f'#!/bin/sh\nexec "{llvm / "lld"}" -flavor darwin "$@"\n')
    f.chmod(0o755)
    darwin = out / "darwin"
    darwin.mkdir(exist_ok=True)
    for name, path in (("any-darwin-any", Path(sdk) / "usr/include"), ("libSystem.tbd", Path(sdk) / "usr/lib/libSystem.tbd")):
        (darwin / name).unlink(missing_ok=True)
        (darwin / name).symlink_to(path)
    (out / "sdk/usr").mkdir(parents=True, exist_ok=True)
    include = out / "sdk/usr/include"
    if not include.exists():
        include.symlink_to(Path(sdk) / "usr/include")
    env = dict(os.environ, LLVM=str(bins), DARWIN=str(darwin), IOS_SDK=sdk)
    if not args.skip_core and not args.rattle:
        quick_core(out, "aarch64-apple-ios", llvm)
    if not args.skip_core or not (MAST / "build/thunks.s").exists():
        run(sys.executable, "tools/signatures.py", "build", str(llvm / "clang"))
    run("bash", "ios/build.sh", *args.parts, env=env)
    print("Local development build:", out / "Mast.ipa")


if __name__ == "__main__":
    main()
