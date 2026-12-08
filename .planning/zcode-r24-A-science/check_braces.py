import glob, sys


def raw_string_end(text, quote_idx):
    """Return (terminator, content start) when quote_idx opens a raw string."""
    if quote_idx == 0 or text[quote_idx - 1] != "R":
        return None
    r_idx = quote_idx - 1
    prefix_start = r_idx
    if r_idx >= 2 and text[r_idx - 2:r_idx + 1] == "u8R":
        prefix_start = r_idx - 2
    elif r_idx >= 1 and text[r_idx - 1:r_idx + 1] in ("uR", "UR", "LR"):
        prefix_start = r_idx - 1
    if prefix_start > 0:
        prev = text[prefix_start - 1]
        if prev.isalnum() or prev == "_":
            return None
    open_paren = text.find("(", quote_idx + 1, quote_idx + 20)
    if open_paren == -1:
        return None
    delimiter = text[quote_idx + 1:open_paren]
    if len(delimiter) > 16 or any(c in delimiter for c in " ()\\"):
        return None
    return ")" + delimiter + '"', open_paren + 1


def strip_cpp_literals_and_comments(text):
    """Blank string/character literals and comments before delimiter counting."""
    out = []
    i = 0
    state = "normal"
    raw_end = ""
    while i < len(text):
        ch = text[i]
        nxt = text[i + 1] if i + 1 < len(text) else ""
        if state == "normal":
            if ch == "/" and nxt == "/":
                state = "line_comment"
                i += 2
                continue
            if ch == "/" and nxt == "*":
                state = "block_comment"
                i += 2
                continue
            if ch == '"':
                raw = raw_string_end(text, i)
                if raw:
                    raw_end, i = raw
                    state = "raw_string"
                else:
                    state = "string"
                    i += 1
                continue
            if ch == "'":
                if i > 0 and nxt and text[i - 1].isdigit() and nxt.isdigit():
                    out.append(ch)  # digit separator, not a character literal
                    i += 1
                else:
                    state = "char"
                    i += 1
                continue
            out.append(ch)
            i += 1
            continue
        if state == "line_comment":
            if ch == "\n":
                out.append(ch)
                state = "normal"
            i += 1
            continue
        if state == "block_comment":
            if ch == "*" and nxt == "/":
                state = "normal"
                i += 2
            else:
                if ch == "\n":
                    out.append(ch)
                i += 1
            continue
        if state in ("string", "char"):
            quote = '"' if state == "string" else "'"
            if ch == "\\":
                i += 2
            elif ch == quote:
                state = "normal"
                i += 1
            else:
                if ch == "\n":
                    out.append(ch)
                i += 1
            continue
        # raw_string
        if text.startswith(raw_end, i):
            state = "normal"
            i += len(raw_end)
        else:
            if ch == "\n":
                out.append(ch)
            i += 1
    return "".join(out)


bad = 0
for f in sorted(glob.glob('tests/test_r24_a_*.cpp')):
    s = strip_cpp_literals_and_comments(open(f, encoding='utf-8').read())
    b = s.count('{') - s.count('}')
    p = s.count('(') - s.count(')')
    flag = '' if (b == 0 and p == 0) else '  <-- UNBALANCED'
    if flag:
        bad += 1
    print(f, 'braces', b, 'parens', p, flag)
sys.exit(1 if bad else 0)
