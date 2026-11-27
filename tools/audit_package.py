#!/usr/bin/env python3
"""Fail a release package, or the source tree, that carries anything made from a game.

    python tools/audit_package.py <folder> [--rom <rom> ...] [--bios <bios>]
                                  [--trusted <pristine copy>=<prefix inside the folder>]
                                  [--allowlist <file>] [--needle <text> ...] [--git]

Nothing Hyperbolic publishes may hold a ROM or BIOS, any part of one (program
code or art, sound, text and other data), code recompiled from one, pictures
or sound captured from a game, a save or setting of the player's, or a personal
path: each game is built on the player's machine from their own ROM
(gbarecomp/docs/GAME_MODULES.md). TempleFrog 0.1.x shipped the game's program,
recompiled, inside its executable; this audit exists so that cannot happen
again without a build failing.

It looks for:
  - files by type (.gba, .bin, .sav, save states, replays, logs, captures) and
    by name (box art, game modules, the player's settings);
  - the names the recompiler gives game functions (gf_afunc_08..., ram_aot_N,
    the BIOS's func_000...), which a build with a game linked in carries;
  - with --rom / --bios (a developer machine): slices taken across the WHOLE of
    each ROM and of the BIOS, so copied code and copied assets are both caught.
    Slices are 24 bytes, every 512 bytes of the file, skipping fills and other
    low-variety runs that occur anywhere;
  - personal strings (--needle, repeatable), as UTF-8 and UTF-16.

--allowlist names a file of regular expressions (tools/package_allowlist.txt):
every file in the folder must match one, whole path, or the audit fails. A
picture or sound captured from a game holds no bytes of the ROM, so nothing
above can recognise one under an innocent name; the allowlist can, because it
is not on the list.

--trusted says a subtree of the folder is a copy of a pristine third-party
tree (the Zig compiler in the game kit): files identical to the pristine copy
are not slice-scanned; a file that differs is scanned like any other, and a
file the pristine copy does not have at all fails the audit.
--git audits only the files git tracks in <folder> (the source tree), and
allows the settings-like file types that are legitimately in a repository.
Exit status 1 and one line per problem when anything is found.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys

BANNED_EXT = re.compile(
    r"\.(gba|agb|gbc|bin|sav|srm|sgm|state\d*|ss\d|replay|log|bmp|wav|mp4|avi|csv|ips|bps|zip|7z)$", re.I)
PLAYER_EXT = re.compile(r"\.(cfg|ini)$", re.I)
BANNED_NAME = re.compile(
    r"^(boxart.*\.tga|backdrop.*\.tga|state\.toml|.*-cart\.(dll|so)|gba-bios\.(dll|so)|"
    r"recompiled.*\.(c|cpp|h)|dispatch_table\.cpp|symbol_map\.cpp)$", re.I)
BANNED_DIR = re.compile(r"(^|[\\/])(native|generated|generated_bios|saves|logs|diagnostics|captures|"
                        r"recomp_cache|roms|bios)([\\/])(?!PUT YOUR )", re.I)
GAME_CODE = [
    re.compile(rb"gf_[at]func_0[0-9A-F]{7}"),       # cart functions
    re.compile(rb"gf_autojt_0[0-9A-F]{7}"),         # cart jump-table entries
    re.compile(rb"\bram_aot_[0-9]+\b"),             # copied-RAM routines
    re.compile(rb"\b[at]func_0000[0-9A-F]{4}\b"),   # BIOS functions
    re.compile(rb"swi_branch_table_[0-9]{2}"),      # BIOS SWI table
]
WIDTH = 24
STEP = 512


def slices(path):
    """24-byte slices across the whole file, one per 512 bytes, varied ones only."""
    data = open(path, "rb").read()
    out = set()
    for off in range(0, len(data) - WIDTH, STEP):
        s = data[off:off + WIDTH]
        # Fills, tables of small numbers and plain text occur in unrelated files.
        if len(set(s)) < 14 or s.isascii():
            continue
        # A counting run (7A 7B 7C ...: an identity or ramp table) is in every
        # C library; SDL2.dll and libstdc++ share one with Buu's Fury's ROM.
        steps = {(s[i + 1] - s[i]) & 0xFF for i in range(WIDTH - 1)}
        if len(steps) <= 2:
            continue
        out.add(s)
    return out


class SliceIndex:
    """Finds any of many fixed-width slices in a file in one pass (needs numpy)."""

    def __init__(self):
        self.by_prefix = {}   # first 4 bytes, as a little-endian number -> {slice: label}
        self.keys = None

    def add(self, label, items):
        for s in items:
            self.by_prefix.setdefault(int.from_bytes(s[:4], "little"), {})[s] = label
        self.keys = None

    def __len__(self):
        return sum(len(v) for v in self.by_prefix.values())

    def find(self, data):
        if not self.by_prefix or len(data) < WIDTH:
            return None
        import numpy as np
        if self.keys is None:
            self.keys = np.array(sorted(self.by_prefix), dtype=np.uint32)
        raw = np.frombuffer(data, dtype=np.uint8)
        chunk = 8 << 20
        for base in range(0, len(raw) - 3, chunk):
            part = raw[base:base + chunk + 3].astype(np.uint32)
            # The 4 bytes at every offset, as one number.
            words = part[:-3] | (part[1:-2] << 8) | (part[2:-1] << 16) | (part[3:] << 24)
            for at in np.flatnonzero(np.isin(words, self.keys)):
                at = base + int(at)
                window = bytes(data[at:at + WIDTH])
                label = self.by_prefix[int.from_bytes(window[:4], "little")].get(window)
                if label:
                    return label, at
        return None


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("folder")
    ap.add_argument("--rom", action="append", default=[])
    ap.add_argument("--bios")
    ap.add_argument("--needle", action="append", default=[])
    ap.add_argument("--trusted", action="append", default=[], metavar="PRISTINE=PREFIX")
    ap.add_argument("--git", action="store_true")
    ap.add_argument("--allowlist")
    ap.add_argument("--exceptions", help="reviewed paths whose name/type findings are noted, not failed "
                                         "(tools/audit_source_exceptions.txt); the byte check still applies")
    args = ap.parse_args()

    excepted = []
    if args.exceptions:
        for line in open(args.exceptions, encoding="utf-8"):
            line = line.strip()
            if line and not line.startswith("#"):
                excepted.append(re.compile(line))
    noted = []

    allowed = []
    if args.allowlist:
        for line in open(args.allowlist, encoding="utf-8"):
            line = line.strip()
            if line and not line.startswith("#"):
                allowed.append(re.compile(line))

    index = SliceIndex()
    for rom in args.rom:
        index.add("ROM " + os.path.basename(rom), slices(rom))
    if args.bios:
        index.add("BIOS", slices(args.bios))
    personal = [n.encode() for n in args.needle if n] + \
               [n.encode("utf-16-le") for n in args.needle if n]

    trusted = []
    for item in args.trusted:
        pristine, prefix = item.rsplit("=", 1)
        trusted.append((os.path.normpath(prefix), pristine))

    if args.git:
        out = subprocess.run(["git", "-C", args.folder, "ls-files", "-z", "--recurse-submodules"],
                             capture_output=True, check=True).stdout
        rel_paths = [p.decode("utf-8", "replace") for p in out.split(b"\0") if p]
    else:
        rel_paths = []
        for dirpath, _, names in os.walk(args.folder):
            for name in names:
                rel_paths.append(os.path.relpath(os.path.join(dirpath, name), args.folder))

    bad = []
    files = scanned = skipped = 0
    for rel in sorted(rel_paths):
        path = os.path.join(args.folder, rel)
        if not os.path.isfile(path):
            continue   # a submodule entry, or a tracked file deleted in the work tree
        name = os.path.basename(rel)
        files += 1
        reviewed = any(e.fullmatch(rel.replace("\\", "/")) for e in excepted)

        def flag(message, reviewed=reviewed):
            (noted if reviewed else bad).append(message)

        if BANNED_EXT.search(name):
            flag("banned file type: " + rel)
        if PLAYER_EXT.search(name) and not args.git:
            flag("settings file: " + rel)
        if BANNED_NAME.match(name):
            flag("ROM-derived or player file: " + rel)
        if BANNED_DIR.search(rel.replace("\\", "/")) and not args.git:
            flag("file in a player or ROM-derived folder: " + rel)

        posix = rel.replace("\\", "/")
        if allowed and not any(a.fullmatch(posix) for a in allowed):
            bad.append("not on the allowlist: " + rel)

        pristine = None
        norm = os.path.normpath(rel)
        for prefix, tree in trusted:
            if norm.startswith(prefix + os.sep):
                candidate = os.path.join(tree, norm[len(prefix) + 1:])
                if os.path.isfile(candidate):
                    pristine = candidate
                else:
                    bad.append("file the pristine %s does not have: %s" % (prefix, rel))
        if pristine and os.path.getsize(pristine) == os.path.getsize(path) and \
                sha256(pristine) == sha256(path):
            skipped += 1
            continue

        data = open(path, "rb").read()
        scanned += 1
        # Recompiler configs name functions by address; they hold no code.
        for pat in ([] if name.endswith(".toml") else GAME_CODE):
            m = pat.search(data)
            if m:
                flag("game code (%s) in %s" % (m.group().decode(), rel))
                break
        hit = index.find(data)
        if hit:
            bad.append("bytes of the %s at offset 0x%X of %s" % (hit[0], hit[1], rel))
        low = data.lower()
        for n in personal:
            if n.lower() in low:
                bad.append("personal string in " + rel)
                break

    for line in bad:
        print("AUDIT FAIL:", line)
    if noted:
        print("audit: %d name/type findings in reviewed upstream files (see --exceptions), "
              "none with ROM or BIOS bytes" % len(noted))
    if not bad:
        print("audit: clean (%d files: %d scanned, %d identical to a trusted tree; %d ROM/BIOS slices, "
              "%d ROM(s)%s)" % (files, scanned, skipped, len(index), len(args.rom),
                                ", BIOS" if args.bios else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
