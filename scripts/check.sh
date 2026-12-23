#!/usr/bin/env bash
# The automatic checks for Hyperbolic that need no ROM, BIOS or full build, except the on-PC build test.
#
#   scripts/check.sh          exit status 0: everything passed; 1: something failed (listed at the end)
#
# Runs from a fresh clone on Linux and macOS (bash 3.2 and BSD tools are enough), needs no network, opens no
# window and makes no sound. Everything it writes goes to a temporary folder or to git-ignored build folders.
# What a machine can't judge here is named on the last line, NOT CHECKED HERE.
set -u
cd "$(dirname "$0")/.." || exit 1
export PYTHONDONTWRITEBYTECODE=1 LC_ALL=C.UTF-8
[ "$(uname)" = Darwin ] && export LC_ALL=en_US.UTF-8

TMP=$(mktemp -d "${TMPDIR:-/tmp}/check.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
failed=""
unchecked=""
nl='
'

# later NAME: puts it on the NOT CHECKED HERE line
later() { [ -z "$1" ] || unchecked="${unchecked:+$unchecked; }$1"; }

# check NAME COMMAND...: runs it, prints ok or FAIL with its output, and goes on either way.
# A line "NOTCHECKED: something" in the output puts that on the NOT CHECKED HERE line.
check() {
    name=$1
    shift
    if "$@" >"$TMP/out" 2>&1; then
        echo "ok    $name"
    else
        echo "FAIL  $name"
        grep -v '^NOTCHECKED: ' "$TMP/out" | tail -n 40 | sed 's/^/        /'
        failed="$failed$nl  - $name"
    fi
    while IFS= read -r line; do later "$line"; done <<LINES
$(sed -n 's/^NOTCHECKED: //p' "$TMP/out")
LINES
}

# Python: 3.11 or newer if there is one (it reads TOML), else what python3 is.
PY=""
for p in python3 python3.14 python3.13 python3.12 python3.11; do
    if command -v "$p" >/dev/null 2>&1 && "$p" -c 'import sys; sys.exit(sys.version_info < (3, 11))' 2>/dev/null; then
        PY=$p
        break
    fi
done
[ -n "$PY" ] || PY=python3
for tool in git "$PY"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "FAIL  $tool is not installed, and every check here needs it"
        exit 1
    fi
done

cat >"$TMP/checks.py" <<'PYTHON'
import json, os, re, shutil, signal, socket, subprocess, sys

problems = []


def bad(message):
    problems.append(message)


def notchecked(what):
    print("NOTCHECKED: " + what)


def git(*args):
    return subprocess.run(["git"] + list(args), stdout=subprocess.PIPE, check=True).stdout


def tracked(*endings):
    """Files git tracks here (submodules are their own repositories), by ending."""
    names = [n.decode("utf-8", "surrogateescape") for n in git("ls-files", "-z").split(b"\0") if n]
    return [n for n in names if os.path.isfile(n) and (not endings or n.lower().endswith(endings))]


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def raw(path):
    with open(path, "rb") as f:
        return f.read()


def is_text(data):
    return b"\0" not in data[:8000]


# ---- leftovers and personal data

def conflicts():
    """No merge conflict markers in any text file."""
    marker = re.compile(rb"^(<{7}|>{7}|\|{7}) ", re.M)
    for name in tracked():
        data = raw(name)
        if is_text(data):
            for m in marker.finditer(data):
                bad("%s:%d: conflict marker" % (name, data.count(b"\n", 0, m.start()) + 1))


HOME_PATH = re.compile(rb"(?<![\w.~}])(?:/home/|/Users/|[A-Za-z]:\\{1,2}Users\\{1,2})([A-Za-z0-9][\w.-]*)")
NOBODY = {b"runner", b"runneradmin", b"user", b"username", b"you", b"yourname", b"name", b"me", b"public", b"shared"}
MAILBOX = re.compile(rb"[\w.+-]+@(?:gmail|googlemail|outlook|hotmail|live|yahoo|icloud|me|proton|protonmail|pm|gmx)\.\w+", re.I)
TAILNET = re.compile(rb"[\w-]+\.ts\.net\b")
LICENCE = re.compile(r"(OFL|LICEN[SC]E|NOTICE|COPYING|AUTHORS|CREDITS)", re.I)  # other people's, published by them
NOREPLY = re.compile(r"(@users\.noreply\.github\.com|^noreply@(github|anthropic)\.com)$")


def machine_name():
    host = socket.gethostname().split(".")[0]
    common = {"localhost", "ubuntu", "debian", "fedora", "archlinux", "macbook", "desktop", "laptop", "raspberrypi"}
    return re.compile(rb"(?<![\w-])" + re.escape(host.encode()) + rb"(?![\w-])", re.I) \
        if len(host) > 5 and host.lower() not in common and not host.startswith(("runner", "fv-az")) else None


HOST = machine_name()


def personal(data, text=True, licence=False):
    """What in these bytes says who or where somebody is. The finding itself is never printed whole."""
    found = []
    for m in HOME_PATH.finditer(data):
        if m.group(1).lower() not in NOBODY:
            found.append((m.start(), "a home folder path"))
    if text:
        found += [(m.start(), "a tailnet name") for m in TAILNET.finditer(data)]
        if not licence:
            found += [(m.start(), "a private e-mail address") for m in MAILBOX.finditer(data)]
        if HOST:
            found += [(m.start(), "this computer's name") for m in HOST.finditer(data)]
    return found


def exif(data):
    """Tags in a JPEG's or PNG's EXIF block that name a place, a person or a device."""
    at = -1
    if data[:2] == b"\xff\xd8":
        at = data.find(b"Exif\0\0", 0, 200000)
        at = at + 6 if at >= 0 else -1
    elif data[:8] == b"\x89PNG\r\n\x1a\n":
        at = data.find(b"eXIf")
        at = at + 4 if at >= 0 else -1
    if at < 0 or data[at:at + 2] not in (b"II", b"MM"):
        return []
    order = "little" if data[at:at + 2] == b"II" else "big"
    ifd = at + int.from_bytes(data[at + 4:at + 8], order)
    count = int.from_bytes(data[ifd:ifd + 2], order)
    names = {0x8825: "GPS position", 0x010F: "camera maker", 0x0110: "camera model", 0x013B: "artist",
             0x013C: "computer name"}
    tags = [int.from_bytes(data[ifd + 2 + 12 * i:ifd + 4 + 12 * i], order) for i in range(min(count, 200))]
    return [names[t] for t in tags if t in names]


def private():
    """No home folders, machine names, private addresses or photo metadata in any tracked file."""
    for name in tracked():
        data = raw(name)
        text = is_text(data)
        for at, what in personal(data, text, bool(LICENCE.search(name))):
            bad("%s%s: %s" % (name, ":%d" % (data.count(b"\n", 0, at) + 1) if text else "", what))
        for what in exif(data):
            bad("%s: picture metadata: %s" % (name, what))


def commits():
    """Commits GitHub doesn't have yet: noreply addresses only, and nothing personal in messages or added lines
    (a line added and taken out again would still be published)."""
    new = ["HEAD", "--not", "--remotes"]
    for line in git("log", "--format=%h %ae %ce", *new).decode("utf-8", "replace").splitlines():
        commit, author, committer = (line.split(" ") + ["", ""])[:3]
        if not NOREPLY.search(author) or not NOREPLY.search(committer):
            bad("commit %s: author or committer is not a GitHub noreply address" % commit)
    commit = "?"
    name = ""
    for line in git("log", "-p", "--no-color", "--no-ext-diff", "--format=commit %h%n%B", *new).split(b"\n"):
        if re.match(rb"commit [0-9a-f]{7,}$", line):
            commit, name = line[7:].decode(), "message"
        elif line.startswith(b"+++ "):
            name = line[6:].decode("utf-8", "replace")
        elif name == "message" or line.startswith(b"+"):
            for _, what in personal(line, True, bool(LICENCE.search(name))):
                bad("commit %s, %s: %s" % (commit, name, what))


# ---- files that must parse

def data_files():
    """Every JSON, TOML and YAML file parses."""
    for name in tracked(".json"):
        try:
            with open(name, encoding="utf-8-sig") as f:
                json.load(f)
        except ValueError as e:
            bad("%s: %s" % (name, e))
    toml = tracked(".toml")
    if toml:
        try:
            import tomllib
        except ImportError:
            notchecked("whether the TOML files parse (needs Python 3.11 or newer)")
        else:
            for name in toml:
                try:
                    tomllib.loads(raw(name).decode("utf-8"))
                except ValueError as e:
                    bad("%s: %s" % (name, e))
    yml = tracked(".yml", ".yaml")
    if yml:
        try:
            import yaml
        except ImportError:
            if not shutil.which("ruby"):
                notchecked("whether the YAML files parse (needs PyYAML or Ruby)")
                return
            for name in yml:
                r = subprocess.run(["ruby", "-ryaml", "-e", "YAML.parse_file(ARGV[0]) or exit 1", name],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if r.returncode:
                    bad("%s: %s" % (name, r.stdout.decode("utf-8", "replace").strip()[-200:]))
        else:
            for name in yml:
                try:
                    yaml.safe_load(read(name))
                except yaml.YAMLError as e:
                    bad("%s: %s" % (name, str(e).replace("\n", " ")))


def scripts():
    """Shell scripts parse with the shell they ask for, Python files compile."""
    for name in tracked():
        first = raw(name)[:80].split(b"\n")[0]
        shell = None
        if first.startswith(b"#!"):
            shell = "bash" if b"bash" in first else "sh" if re.search(rb"\bsh\b", first) else None
        elif name.endswith(".sh"):
            shell = "bash"
        if shell:
            r = subprocess.run([shell, "-n", name], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            if r.returncode:
                bad(r.stdout.decode("utf-8", "replace").strip())
    for name in tracked(".py"):
        try:
            import warnings
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")
                compile(raw(name), name, "exec")
        except (SyntaxError, ValueError) as e:
            bad("%s:%s: %s" % (name, getattr(e, "lineno", "?"), e))
    ps1 = tracked(".ps1")
    if ps1 and not shutil.which("pwsh"):
        notchecked("PowerShell syntax of " + ", ".join(ps1))
    elif ps1:
        for name in ps1:
            code = ("$e=$null; [void][System.Management.Automation.Language.Parser]::ParseFile("
                    "(Resolve-Path '%s'),[ref]$null,[ref]$e); $e | %% { $_.ToString() }; exit $e.Count" % name)
            r = subprocess.run(["pwsh", "-NoProfile", "-Command", code], stdout=subprocess.PIPE)
            if r.returncode:
                bad("%s: %s" % (name, r.stdout.decode("utf-8", "replace").strip()))


# ---- links

VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}
OPTIONAL = {"p", "li", "dt", "dd", "tr", "td", "th", "thead", "tbody", "tfoot", "option", "colgroup"}


def parse_html(text, whole=True):
    """(links, ids, problems) of a page; whole=False for HTML inside Markdown."""
    from html.parser import HTMLParser
    links, ids, wrong, open_tags = [], [], [], []

    class Page(HTMLParser):
        def handle_starttag(self, tag, attrs):
            line = self.getpos()[0]
            for key, value in attrs:
                if key in ("id",) or (tag == "a" and key == "name"):
                    if value in ids:
                        wrong.append((line, 'id "%s" is used twice' % value))
                    ids.append(value)
                elif key in ("href", "src", "poster") and value is not None:
                    links.append((line, value))
                elif key == "srcset" and value:
                    links.extend((line, part.split()[0]) for part in value.split(",") if part.split())
                elif key == "content" and value and re.match(r"https?://\S+$", value):
                    links.append((line, value))
            if tag not in VOID and tag not in OPTIONAL:
                open_tags.append((tag, line))

        def handle_startendtag(self, tag, attrs):
            depth = len(open_tags)
            self.handle_starttag(tag, attrs)
            del open_tags[depth:]  # <path/> and the like close themselves

        def handle_endtag(self, tag):
            if tag in VOID or tag in OPTIONAL:
                return
            if open_tags and open_tags[-1][0] == tag:
                open_tags.pop()
            else:
                wrong.append((self.getpos()[0], "</%s> closes nothing that is open%s" % (
                    tag, " (<%s> from line %d is)" % open_tags[-1] if open_tags else "")))

    page = Page()
    page.feed(text)
    page.close()
    if whole:
        wrong += [(line, "<%s> is never closed" % tag) for tag, line in open_tags]
    return links, ids, wrong if whole else []


def blank(m):
    return re.sub(r"[^\n]", " ", m.group())


def markdown(text):
    """(links, anchors) of a Markdown file, code left out, headings as GitHub names them."""
    body = re.sub(r"^( {0,3})(```+|~~~+).*?^\s*\2[^\n]*$", blank, text, flags=re.M | re.S)
    plain = re.sub(r"(`+)(?!`).+?(?<!`)\1(?!`)", blank, body)
    links = [(plain.count("\n", 0, m.start()) + 1, m.group(1).strip("<>"))
             for m in re.finditer(r"\]\(\s*(<[^>]*>|[^\s()]*(?:\([^\s()]*\)[^\s()]*)*)(?:\s+[\"'][^)]*)?\s*\)", plain)]
    links += [(plain.count("\n", 0, m.start()) + 1, m.group(1))
              for m in re.finditer(r"^ {0,3}\[[^\]^]+\]:\s+(\S+)", plain, re.M)]
    more, ids, _ = parse_html(plain, whole=False)
    anchors, seen = set(ids), {}
    for m in re.finditer(r"^ {0,3}#{1,6}\s+(.+?)\s*#*\s*$", body, re.M):
        title = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", m.group(1))
        title = re.sub(r"<[^>]+>", "", title).replace("`", "").replace("*", "")
        slug = re.sub(r"[^\w\- ]", "", title.strip().lower()).replace(" ", "-")
        n = seen.get(slug, 0)
        seen[slug] = n + 1
        anchors.add(slug if n == 0 else "%s-%d" % (slug, n))
    return links + more, anchors


def anchors_of(path):
    text = read(path)
    return markdown(text)[1] if path.endswith(".md") else set(parse_html(text)[1])


def link_check(repo, site):
    """Links inside the project, in every .md and .html file: the file is in git and the #heading is there. Links to
    this repository on GitHub and to its own site count as inside. site: the folder GitHub Pages serves."""
    from urllib.parse import unquote
    files = set(tracked())
    folders = {os.path.dirname(f) for f in files}
    for f in list(folders):
        while f:
            folders.add(f)
            f = os.path.dirname(f)
    submodules = [line.split("\t")[1] for line in git("ls-files", "-s").decode().splitlines() if line[:6] == "160000"]
    here = "https://github.com/devall96/%s" % repo
    pages = "https://devall96.github.io/" + ("" if repo.endswith(".github.io") else repo + "/")
    other_pages = repo.endswith(".github.io")
    for name in tracked(".md", ".html"):
        text = read(name)
        if name.endswith(".md"):
            links = markdown(text)[0]
        else:
            links, _, wrong = parse_html(text)
            for line, what in wrong:
                bad("%s:%d: %s" % (name, line, what))
        for line, link in links:
            target, _, anchor = link.partition("#")
            target = unquote(target.split("?")[0])
            base = os.path.dirname(name)
            if target.lower().startswith(here.lower()) and target[len(here):len(here) + 1] in ("", "/"):
                m = re.match(r"/(?:blob|tree|raw)/(?:main|HEAD)/(.*)$", target[len(here):])
                if m:
                    target, base = m.group(1), ""
                elif target[len(here):] in ("", "/") and anchor not in ("", "readme"):  # GitHub's own id
                    target, base = "README.md", ""
                else:
                    continue
            elif target.startswith(pages) or target == pages[:-1]:
                target, base = target[len(pages):] or "index.html", site
                if other_pages and "/" in target and target.split("/")[0] not in folders:
                    continue  # another project's own site
            elif re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:|//", target) or "${" in link:
                continue
            path = os.path.normpath(os.path.join(base, target)) if target else name
            if path == ".":
                path = "index.html" if name.endswith(".html") else ""
            if path in folders and name.endswith(".html"):
                path = os.path.join(path, "index.html")
            if any(path == s or path.startswith(s + "/") for s in submodules) or (path == "" or path in folders):
                continue
            if path not in files:
                bad("%s:%d: %s is not in the repository" % (name, line, link))
            elif anchor and path.endswith((".md", ".html")) and anchor not in anchors_of(path):
                bad("%s:%d: %s has no heading or id #%s" % (name, line, path, anchor))


# ---- running things

def run_limited(seconds, command):
    """Runs a command with a time limit (macOS has no timeout command) and hands on its exit status."""
    p = subprocess.Popen(command, start_new_session=True, stdin=subprocess.DEVNULL)
    try:
        return p.wait(timeout=float(seconds))
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        print("stopped: still running after %s seconds" % seconds)
        return 124


# ---- this project

def versions():
    """CMakeLists.txt's version has release notes, and the website offers one version throughout: that one, or, while
    a new version is being made and isn't tagged yet, the one before."""
    version = re.search(r"^project\(Hyperbolic VERSION ([0-9.]+)", read("CMakeLists.txt"), re.M).group(1)
    notes = "docs/release-notes-%s.md" % version
    if not os.path.isfile(notes):
        bad("CMakeLists.txt says %s, but %s is missing" % (version, notes))
    for name in tracked(".md"):
        m = re.match(r"docs/release-notes-([0-9.]+)\.md$", name)
        if m:
            files = re.findall(r"[Hh]yperbolic-([0-9]+\.[0-9]+\.[0-9]+)-(?:windows|linux|macos)", read(name))
            if not files or set(files) != {m.group(1)}:
                bad("%s names downloads of version %s" % (name, ", ".join(sorted(set(files))) or "none"))
    page = read("docs/index.html")
    shown = re.findall(r"VERSION ([0-9.]+[0-9])", page) + re.findall(r"/download/v([0-9.]+[0-9])/", page) + \
        re.findall(r"[Hh]yperbolic-([0-9]+\.[0-9]+\.[0-9]+)-(?:windows|linux|macos)", page)
    if len(shown) < 10:
        bad("docs/index.html: expected the version in the banner and three download buttons, found %d mentions" % len(shown))
    if len(set(shown)) != 1:
        bad("docs/index.html mixes versions: " + ", ".join(sorted(set(shown))))
    elif shown[0] != version:
        if git("tag", "--list", "v" + version).strip():
            bad("docs/index.html still offers %s, but v%s is tagged" % (shown[0], version))
        else:
            notchecked("the website still offers %s while the code is %s: right only until %s is released" % (
                shown[0], version, version))


def games():
    """The three games are described the same way everywhere: src/games.cpp, game.toml, recomplauncher.json, the
    README and the cheat packages. A wrong hash or code here means a player's ROM is refused."""
    row = re.compile(r'\{"(\w+)", "([^"]+)", "[^"]+", "(\d{4})", "(\w{4})",\s*"([0-9a-f]{40})", 0x([0-9A-F]{8})u,\s*"([^"]+)"')
    table = {m.group(1): m.groups()[1:] for m in row.finditer(read("src/games.cpp"))}
    if sorted(table) != ["buu", "log", "log2"]:
        bad("src/games.cpp: expected the games buu, log and log2, found %s" % sorted(table))
    launcher = json.loads(read("recomplauncher.json"))
    inputs = {i["id"]: i for i in launcher["inputs"]}
    names = {g["id"]: g["name"] for g in launcher["games"]}
    readme = read("README.md")
    cheats = "".join(read(n) for n in tracked("manifest.toml"))
    bios = set(re.findall(r'^\[bios\][^\[]*?^sha1 = "([0-9a-f]{40})"', "".join(
        read(n) for n in tracked("game.toml")), re.M | re.S))
    if len(bios) != 1 or list(bios)[0] not in readme:
        bad("the BIOS's SHA-1 differs between the game.toml files and the README")
    for game, (title, year, code, sha1, crc, slug) in sorted(table.items()):
        toml = read("games/%s/game.toml" % game)
        for what, there in (
                ("game.toml's id", 'id = "%s"' % code in toml),
                ("game.toml's sha1 (under identity and rom)",
                 set(re.findall(r'^sha1 = "(\w+)"', toml, re.M)) - bios == {sha1}),
                ("recomplauncher.json's name", names.get(game) == title),
                ("recomplauncher.json's code", inputs.get("rom-" + game, {}).get("check", {}).get("ids") == [code]),
                ("recomplauncher.json's crc32",
                 [d["crc32"] for d in inputs.get("rom-" + game, {}).get("dumps", [])] == [crc.lower()]),
                ("the README's game code", re.search(r"\| %s \| `%s` \|" % (year, code), readme)),
                ("the README's SHA-1", "`%s`" % sha1 in readme),
                ("the cheat package's target", 'game_id = "%s"\nrom_sha1 = "%s"' % (slug, sha1) in cheats)):
            if not there:
                bad("%s: %s does not match src/games.cpp" % (game, what))


def cmake_files():
    """Every source and asset CMakeLists.txt names exists, and every .cpp in src/ is built."""
    text = re.sub(r"#.*", "", read("CMakeLists.txt"))
    listed = set(re.findall(r"\bsrc/[\w./-]+\.(?:cpp|rc)", text))
    fonts = ["third_party/fonts/" + f for f in re.findall(r"\$\{HYPERBOLIC_FONTS\}/([\w./-]+)", text)]
    assets = re.findall(r"\$\{CMAKE_CURRENT_SOURCE_DIR\}/((?:art|tools)/[\w./-]+\.\w+)", text)
    if not listed or not fonts or not assets:
        bad("CMakeLists.txt: found no sources, fonts or art to look for; this check needs updating")
    files = set(tracked())
    for name in sorted(listed.union(fonts, assets)):
        if name not in files:
            bad("CMakeLists.txt names %s, which is not in git" % name)
    for name in tracked(".cpp"):
        if name.startswith("src/") and name not in listed:
            bad("%s is not in CMakeLists.txt, so nothing builds it" % name)


def allowlists():
    """The lists the package audit reads hold valid regular expressions."""
    for name in tracked(".txt"):
        if re.match(r"tools/(package_allowlist|audit_source_exceptions)", name):
            for n, line in enumerate(read(name).splitlines(), 1):
                if line.strip() and not line.startswith("#"):
                    try:
                        re.compile(line.strip())
                    except re.error as e:
                        bad("%s:%d: %s" % (name, n, e))


def submodules():
    """A submodule that is checked out is at the commit this repository pins."""
    for line in git("submodule", "status").decode().splitlines():
        if line[0] in "+U":
            bad("%s is not at the pinned commit: commit the new pin, or run git submodule update" % line.split()[1])


def compiles(compiler):
    """Each source file compiles (syntax and types, nothing is linked)."""
    if not os.path.isfile("gbarecomp/external/arm-recomp-core/CMakeLists.txt") and \
            not os.path.isdir("gbarecomp/external/arm-recomp-core/profiles") or not os.path.isdir("recomp-ui/src"):
        notchecked("whether the C++ compiles (run git submodule update --init --recursive first)")
        return
    include = ["src"] + ["gbarecomp/src/" + d for d in ("armv4t", "gba", "runtime", "debug")] + \
        ["recomp-ui/src", "recomp-ui/src/third_party/imgui"]
    sdl = []
    if shutil.which("pkg-config"):
        r = subprocess.run(["pkg-config", "--cflags", "sdl2"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        sdl = r.stdout.decode().split() if r.returncode == 0 else []
    bundled = "gbarecomp/platform/android/third_party/SDL/include"
    if not sdl and os.path.isfile(bundled + "/SDL.h"):
        sdl = ["-I" + bundled]
    flags = ["-std=c++20", "-fsyntax-only", "-w"] + ["-I" + d for d in include] + sdl + [
        "-DGBARECOMP_ENABLE_MODS=1", "-DHYPERBOLIC_HQX=1", "-DGBAGAME_RECOMP_UI", '-DGBARECOMP_GAME_VERSION="check"',
        "-DGBARECOMP_DEFAULT_DEBUG_PORT=19930", '-DGBARECOMP_WINDOW_TITLE="Hyperbolic"',
        '-DGBARECOMP_DEFAULT_GAME_CONFIG="games/buu/game.toml"']
    left_out = ["src/game_launcher_boot.cpp"]  # recomp-ui's launcher seam: only its CMake script sets that up
    from concurrent.futures import ThreadPoolExecutor

    def one(name):
        r = subprocess.run([compiler] + flags + [name], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return name, r.returncode, r.stdout.decode("utf-8", "replace")

    names = [n for n in tracked(".cpp") if n.startswith("src/") and n not in left_out]
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        for name, status, output in pool.map(one, names):
            if status and not sdl and re.search(r"fatal error: '?SDL\w*\.h", output):
                left_out.append(name)
            elif status:
                bad("\n".join(line for line in output.splitlines() if "error" in line)[:600] or name + ": " + output[:300])
    notchecked("whether %s compile%s (needs %s)" % (", ".join(left_out), "s" if len(left_out) == 1 else "",
               "the full build" if len(left_out) == 1 else "SDL2's headers and the full build"))


if __name__ == "__main__":
    what = sys.argv[1]
    if what == "limit":
        sys.exit(run_limited(sys.argv[2], sys.argv[3:]))
    globals()[what](*sys.argv[2:])
    for p in problems:
        print(p)
    sys.exit(1 if problems else 0)
PYTHON
py() { "$PY" "$TMP/checks.py" "$@"; }

# ---- the checks
check "no conflict markers" py conflicts
check "no personal data or photo metadata in the files" py private
check "commits not on GitHub yet: noreply address, nothing personal" py commits
check "JSON, TOML and YAML files parse" py data_files
check "shell scripts and Python tools have no syntax errors" py scripts
check "links and pictures in the documents and on the website exist" py link_check Hyperbolic docs
check "version: CMakeLists.txt, release notes and website agree" py versions
check "the three games' codes and hashes agree everywhere" py games
check "CMakeLists.txt builds every source file and names no missing one" py cmake_files
check "package allowlists are valid" py allowlists
check "submodules are at their pinned commits" py submodules
# The same audit as the first step of .github/workflows/linux.yml, over the submodules that are checked out.
check "source audit: nothing made from a game (tools/audit_package.py)" \
    "$PY" tools/audit_package.py . --git --exceptions tools/audit_source_exceptions.txt

CXX=${CXX:-$(command -v clang++ || command -v g++ || command -v c++)}
if [ -n "$CXX" ]; then
    check "the C++ compiles (syntax and types only)" py compiles "$CXX"
else
    later "whether the C++ compiles (no C++ compiler here)"
fi

later "the engine's own tests, the menu's among them (scripts/engine-tests.sh)"
later "how a game is built on the player's PC when something goes wrong (ctest -R game_build, README.md)"
later "the full build and the packages (GitHub's Linux AppImage and macOS app workflows; tools/package_release.ps1 on Windows)"
later "each game built from a real ROM and BIOS, played, saved and loaded on Windows, Linux and Mac"
later "the audit's byte check against the ROMs and the BIOS (--rom, --bios)"
later "frame times (tools/perf)"
later "how it looks and sounds"

# ---- the result
echo
commit=$(git rev-parse --short HEAD 2>/dev/null)
if [ -n "$(git status --porcelain 2>/dev/null)" ]; then
    echo "Checked: the working folder on top of $commit, which has changes that are not in a commit."
else
    echo "Checked: commit $commit, in ${SECONDS}s."
fi
if [ -n "$failed" ]; then
    echo "FAILED:$failed"
else
    echo "All checks passed."
fi
echo "NOT CHECKED HERE: $unchecked"
[ -z "$failed" ]
