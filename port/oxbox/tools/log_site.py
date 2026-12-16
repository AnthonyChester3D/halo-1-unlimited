#!/usr/bin/env python3
"""log_site.py ELF ADDRESS... : what a debug.txt "(message at ADDRESS)" or "(network event at ADDRESS)" line is.

Since v1.314 an Xbox build writes a message no console's debug.txt had ever shown (Bungie's error() and
network_event() calls renamed error_where()/network_event_where(), errors.h) as only its code's address. This
names the function holding that address (from the build's oxbox.elf, which has no line table) and lists the texts
of the renamed calls in that function's source, in source order: the address is just after one of them.

Run from the repository's root, with the oxbox.elf of the build that wrote the line."""
import os, re, subprocess, sys

def functions(elf):
    out = subprocess.run(['llvm-nm', '-S', '--defined-only', elf], capture_output=True, text=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4 and parts[2] in 'tT':
            yield int(parts[0], 16), int(parts[1], 16), parts[3]

CALL = re.compile(r'\b(error_where|network_event_where)\s*\(([^"]*)("(?:[^"\\]|\\.)*")')

def definition(text, name):
    """the body of the function NAME defined in TEXT, and its first line, or None"""
    for m in re.finditer(r'^[\w \t*]*\b%s\s*\(' % re.escape(name), text, re.M):
        depth, i = 1, m.end()
        while i < len(text) and depth:
            depth += {'(': 1, ')': -1}.get(text[i], 0)
            i += 1
        rest = text[i:].lstrip()
        if not rest.startswith('{'):
            continue
        start = text.index('{', i)
        depth, j = 0, start
        while j < len(text):
            depth += text[j] == '{'
            depth -= text[j] == '}'
            if depth == 0:
                break
            j += 1
        return text[start:j], text.count('\n', 0, start) + 1
    return None

def source_calls(name):
    """the renamed calls in the function's body; else (inlined) those in the rest of its file"""
    for root in ('source', 'port'):
        for directory, _, files in os.walk(root):
            for file in files:
                if not file.endswith('.c'):
                    continue
                path = os.path.join(directory, file)
                text = open(path, encoding='latin-1').read()
                found = definition(text, name)
                if not found:
                    continue
                body, line0 = found
                calls = [(path, line0 + body.count('\n', 0, c.start()), c.group(1), c.group(3)) for c in CALL.finditer(body)]
                if calls:
                    return calls, False
                return [(path, text.count('\n', 0, c.start()) + 1, c.group(1), c.group(3)) for c in CALL.finditer(text)], True
    return [], False

def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    table = sorted(functions(sys.argv[1]))
    for text in sys.argv[2:]:
        address = int(text, 16)
        hit = [f for f in table if f[0] <= address < f[0] + max(f[1], 1)]
        if not hit:
            print('%08x: in no function of %s' % (address, sys.argv[1]))
            continue
        start, size, name = hit[0]
        print('%08x: %s+%#x' % (address, name, address - start))
        calls, whole_file = source_calls(name)
        if whole_file:
            print('  (none in its own body: one inlined from elsewhere in its file, among these)')
        for path, line, kind, literal in calls:
            print('  %s:%d %s %s' % (path, line, kind, literal))
        if not calls:
            print('  (no renamed call found in its source)')

if __name__ == '__main__':
    main()
