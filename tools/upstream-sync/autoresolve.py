#!/usr/bin/env python3
"""Resolve what it safely can of a `git merge` of upstream into this fork.

Run from the repository root, in the middle of a merge made with
merge.conflictStyle=diff3, on the files `git diff --name-only --diff-filter=U`
lists. Files it fully resolves are `git add`ed; the rest keep their markers.

C/C++ sources, one hunk at a time:
  1. upstream only changed comments or whitespace     -> the fork's side
  2. the fork only changed comments or whitespace     -> upstream's side
  3. both sides have the same code                    -> the fork's side
  4. the hunk is a feature the fork leaves out        -> the fork's side
     (FORK_DROPPED: upstream's base had it, the fork's side does not)
  5. the base had no code there, both sides added     -> fork's, then upstream's
     (listed in the report to check)
  anything else stays a conflict.

README*.md and docs/: the fork's own text, whole file (upstream's changes are
listed so their news can be carried over by hand).

Writes a Markdown report (--report) and prints the number of files left.
"""
import argparse
import re
import subprocess
import sys

# Upstream features the fork deliberately does not have. A hunk whose base
# code names one of these and whose fork side no longer does keeps the fork.
FORK_DROPPED = [
    "bootLanguagePicker",              # the boot language picker
    "g_b3", "b3On", "b3Plate", "B3_",  # the "3DS" bottom-screen layout
]

C_EXT = (".c", ".h", ".cpp", ".hpp", ".cc", ".inc")


def git(*args, check=True):
    return subprocess.run(["git", *args], check=check, capture_output=True,
                          text=True).stdout


def code_only(lines):
    s = "".join(lines)
    s = re.sub(r"/\*.*?\*/", " ", s, flags=re.S)
    s = re.sub(r"//[^\n]*", " ", s)
    return re.sub(r"\s+", " ", s).strip()


def resolve_c(path, notes):
    data = open(path, "rb").read().decode("utf-8", "surrogateescape")
    lines = data.splitlines(keepends=True)
    out, i = [], 0
    stats = dict(comment=0, same=0, dropped=0, both=0, manual=0)
    while i < len(lines):
        if not lines[i].startswith("<<<<<<< "):
            out.append(lines[i])
            i += 1
            continue
        ours, base, theirs, hunk = [], [], [], [lines[i]]
        cur, j = ours, i + 1
        while not lines[j].startswith(">>>>>>> "):
            line = lines[j]
            hunk.append(line)
            if line.startswith("||||||| "):
                cur = base
            elif line.rstrip("\r\n") == "=======":
                cur = theirs
            else:
                cur.append(line)
            j += 1
        hunk.append(lines[j])
        o, b, t = code_only(ours), code_only(base), code_only(theirs)
        at = len(out) + 1
        if t == b:
            out += ours; stats["comment"] += 1
        elif o == b:
            out += theirs; stats["comment"] += 1
        elif o == t:
            out += ours; stats["same"] += 1
        elif any(k in b and k not in o for k in FORK_DROPPED):
            out += ours; stats["dropped"] += 1
            notes.append(f"`{path}:{at}`: recurso que o fork deixa de fora, ficou o lado do fork")
        elif not b:
            out += ours + theirs; stats["both"] += 1
            notes.append(f"`{path}:{at}`: os dois lados acrescentaram código, ficaram os dois (conferir)")
        else:
            out += hunk; stats["manual"] += 1
            notes.append(f"`{path}:{at}`: **conflito a resolver à mão**")
        i = j + 1
    open(path, "wb").write("".join(out).encode("utf-8", "surrogateescape"))
    return stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--report", default="upstream-sync-report.md")
    ap.add_argument("--tag", default="upstream")
    ap.add_argument("files", nargs="*")
    a = ap.parse_args()

    stages = {}
    for row in git("ls-files", "-u", "-z").split("\0"):
        if row:
            meta, path = row.split("\t", 1)
            stages.setdefault(path, set()).add(meta.split()[2])

    base = git("merge-base", "HEAD", "MERGE_HEAD", check=False).strip()[:10] or f"{a.tag}^"
    rows, notes, left = [], [], []
    for path in a.files:
        st = stages.get(path, set())
        if not {"1", "2", "3"} <= st:
            rows.append(f"| `{path}` | apagado ou criado de um lado só | à mão |")
            left.append(path)
            continue
        if path.startswith("docs/") or re.match(r"README[^/]*\.md$", path):
            git("checkout", "--ours", "--", path)
            git("add", "--", path)
            rows.append(f"| `{path}` | texto do fork mantido | ver novidades do upstream |")
            notes.append(f"`{path}`: o upstream mudou este texto; passar à mão o que interessar "
                         f"(`git diff {base} {a.tag} -- '{path}'`)")
            continue
        if not path.endswith(C_EXT):
            rows.append(f"| `{path}` | não é C | à mão |")
            left.append(path)
            continue
        s = resolve_c(path, notes)
        done = s["manual"] == 0
        if done:
            git("add", "--", path)
        else:
            left.append(path)
        rows.append(f"| `{path}` | {s['comment']} só comentário, {s['same']} iguais, "
                    f"{s['dropped']} recurso do fork, {s['both']} os dois | "
                    f"{'resolvido' if done else str(s['manual']) + ' à mão'} |")

    with open(a.report, "w") as f:
        f.write(f"### Conflitos da fusão com `{a.tag}`\n\n")
        if rows:
            f.write("| Arquivo | Resolvido automaticamente | Situação |\n|---|---|---|\n")
            f.write("\n".join(rows) + "\n\n")
        else:
            f.write("Nenhum conflito.\n\n")
        if notes:
            f.write("**Para conferir:**\n\n" + "\n".join(f"- {n}" for n in notes) + "\n")
    print(len(left))


if __name__ == "__main__":
    sys.exit(main())
