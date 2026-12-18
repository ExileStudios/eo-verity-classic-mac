"""Check the linked PowerPC caches: a host build cannot reproduce RetroPPC's weak BSS layout."""

import subprocess
import sys


def check_caches(binary):
    symbols = subprocess.check_output(["powerpc-apple-macos-nm", "-n", "-C", binary], text=True)
    bss = set()
    caches = {}
    for line in symbols.splitlines():
        fields = line.split(maxsplit=2)
        if len(fields) != 3 or fields[1] not in ("b", "B"):
            continue
        address, _, name = fields
        start = int(address, 16)
        bss.add((start, name))
        if name == "classic::Edges()::edges":
            caches[name] = (start, 64 * (3 * 4 + 16))  # MinimapEdges::Row on PowerPC
        elif name.startswith("classic::GraphicIndex<") and name.endswith("::slots"):
            caches[name] = (start, 64 * 2)

    if len(caches) != 3:
        sys.exit(f"Expected minimap, tile and object caches in {binary}, found {list(caches)}")
    errors = []
    for cache, (start, size) in caches.items():
        overlaps = [name for addr, name in sorted(bss) if name != cache and start <= addr < start + size]
        if overlaps:
            errors.append(f"{cache} at {start:#x} overlaps {', '.join(overlaps[:6])}")
    if errors:
        sys.exit("\n".join(errors))
    print("PowerPC minimap, tile and object caches have separate storage")


if __name__ == "__main__":
    check_caches(sys.argv[1])
