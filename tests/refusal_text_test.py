"""Every text the core can give a user (refusals, notes and the lines of the command line) is in words the user can
act on: no game address ("0x...", "%#x") and no source file line (".cpp"). The scan reads every string literal of
src/core/*.c and src/ui/*.cpp, with the comments taken out, so a refusal that no other test reaches is checked too.

    python3 refusal_text_test.py <src/core folder> <src/ui folder>

Exit code 0 when no literal has one."""
import glob
import os
import re
import sys

COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
BAD = re.compile(r'0x|%#l?l?x|\.cpp', re.I)


def literals(text):
    """The string literals of C source, with the comments skipped and adjacent literals joined, as (line, text)."""
    out, last_end = [], None
    for m in COMMENT.finditer(text):
        token = m.group(0)
        if not token.startswith('"'):
            continue
        line = text.count("\n", 0, m.start()) + 1
        if out and last_end is not None and not text[last_end:m.start()].strip():
            out[-1] = (out[-1][0], out[-1][1] + token[1:-1])
        else:
            out.append((line, token[1:-1]))
        last_end = m.end()
    return out


def main(argv):
    files = sorted(p for folder in argv[1:] for p in glob.glob(os.path.join(folder, "*.c")) +
                   glob.glob(os.path.join(folder, "*.cpp")))
    bad, count = [], 0
    for path in files:
        for line, text in literals(open(path, encoding="utf-8").read()):
            count += 1
            if BAD.search(text):
                bad.append(f"{os.path.basename(path)}:{line}: {text}")
    print(f"{len(files)} files, {count} string literals")
    if not files or count == 0:
        print("FAIL: no source read")
        return 1
    for b in bad:
        print("FAIL: an address or a source line in a text a user sees:", b)
    print("all passed" if not bad else f"{len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
