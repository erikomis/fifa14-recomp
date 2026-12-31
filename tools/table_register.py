#!/usr/bin/env python3
"""Replace tens of thousands of SetFunction() calls in *_register.cpp with a static table + loop."""
import os
import re
import sys

for path in sys.argv[1:]:
    lines = open(path).read().splitlines()
    pat = re.compile(r"^\s*registrar->SetFunction\((0x[0-9A-Fa-f]+),\s*(\w+)\);$")
    entries = [m.groups() for m in map(pat.match, lines) if m]
    if not entries:
        print(path, "already converted or 0 entries")
        continue
    others = [l for l in lines if not pat.match(l)]
    print(path, "entries:", len(entries))
    idx = next(
        n for n, l in enumerate(others)
        if ("RegisterFunctions(" in l or "ReXModule_Register(" in l)
    )
    insert_at = idx - 1 if idx > 0 and others[idx - 1].startswith('extern "C"') else idx
    body = "\n".join(f"    {{{a}, {f}}}," for a, f in entries)
    table = [
        "namespace {",
        f"using RexGuestFunction = decltype(&{entries[0][1]});",
        "constexpr struct { uint32_t address; RexGuestFunction function; } kGuestFunctions[] = {",
        body,
        "};",
        "}  // namespace",
        "",
    ]
    loop = [
        "  for (const auto& entry : kGuestFunctions) {",
        "    registrar->SetFunction(entry.address, entry.function);",
        "  }",
    ]
    out = others[:insert_at] + table + others[insert_at:idx + 1] + loop + others[idx + 1:]
    open(path, "w").write("\n".join(out) + "\n")
