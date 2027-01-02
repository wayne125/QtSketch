import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RULES = []


def require(condition, message=""):
    """Fail the current check. Unlike assert, this still runs under python -O."""
    if not condition:
        raise AssertionError(message)


def rule(fn):
    RULES.append(fn)
    return fn


def read(relpath):
    path = os.path.join(ROOT, relpath.replace("/", os.sep))
    with open(path, encoding="utf-8") as f:
        return f.read()


def all_qml_files():
    excluded = {"dist", "archive", "indigo", "imago", "zlib", "Testing"}
    out = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [
            d for d in dirnames
            if not d.startswith("build") and not d.startswith(".") and d not in excluded
        ]
        for fn in filenames:
            if fn.endswith(".qml"):
                rel = os.path.relpath(os.path.join(dirpath, fn), ROOT).replace("\\", "/")
                out.append(rel)
    return sorted(out)


def qml_block(src, start):
    """Text from `start` to the brace that closes its first block."""
    i = src.index(start)
    depth = 0
    for j in range(src.index("{", i), len(src)):
        depth += {"{": 1, "}": -1}.get(src[j], 0)
        if depth == 0:
            return src[i:j + 1]
    raise AssertionError(f"unclosed block: {start}")


def _find_enclosing_open_brace(src, idx):
    depth = 0
    for j in range(idx - 1, -1, -1):
        c = src[j]
        if c == "}":
            depth += 1
        elif c == "{":
            if depth == 0:
                return j
            depth -= 1
    return -1


def qml_enclosing_block(src, marker):
    """Text of the QML object block enclosing `marker`."""
    start = _find_enclosing_open_brace(src, src.index(marker))
    require(start >= 0, f"no enclosing block for {marker}")
    depth = 0
    for j in range(start, len(src)):
        depth += {"{": 1, "}": -1}.get(src[j], 0)
        if depth == 0:
            return src[start:j + 1]
    raise AssertionError(f"unclosed enclosing block for {marker}")
