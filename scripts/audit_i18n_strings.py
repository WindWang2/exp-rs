#!/usr/bin/env python3
"""audit_i18n_strings.py — single-source mechanical classifier for user-visible
string literals (Track 17 R4, WP-A/WP-F).

Classification rules (single point of truth, aligned with tests/test_i18n.cpp
"[i18n][sweep]" whose 12-API unwrapped-literal regex is the pre-existing
mechanical rule; this script extends the same API set and adds Chinese-literal
and format/concat detection):

  tr_wrapped_en literal wrapped by tr( / QCoreApplication::translate( /
               QObject::tr( / QT_TRANSLATE_NOOP(, English source — in contract
  tr_zh_source tr()-wrapped but the source literal itself contains Han chars
               (violates the English-source convention, docs/i18n.md) —
               migration targets: English source + zh translation backfill
  hard_zh      user-visible API receives a bare literal containing Han chars
  hard_en      user-visible API receives a bare ASCII literal
  fmt_concat   user-visible API argument concatenates a bare literal with
               non-literal parts (+, QString::number, .arg) without tr()
  nonui_zh     Chinese literal whose statement does not reach a user-visible
               API (data faces, agent/CLI text, JSON payloads) — exemption
               candidates, each recorded with line number for review
  log_zh       Chinese literal inside a qDebug/qWarning/qCritical/qInfo/QLogging
               statement — exempt by rule D1/D2
  comment_zh   Han chars inside comments — exempt (not strings)

Exit code 0 always for the audit itself; use --gate with baseline JSON to
enforce no-regression (WP-F).  --selftest runs constructive pos/neg cases.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

# Core set: identical to tests/test_i18n.cpp sweep regex (do not drift).
CORE_APIS = [
    "setText", "setWindowTitle", "setTitle", "addItem", "insertItem",
    "addAction", "setToolTip", "setStatusTip", "setPlaceholderText",
    "showMessage", "setLabelText", "setTabText",
]
# Extension set: user-visible sinks that pass the same bare-literal shape.
EXT_APIS = [
    "addItems", "setItemText", "setCheckableText", "setDescription",
    "setSubtitle", "setStatusMessage", "setNotificationText", "setButtonText",
    "addTab", "insertTab", "setSectionText", "setFooterText", "setHeaderText",
]
TR_WRAPPER_RE = re.compile(
    r"\b(?:tr|QObject::tr|QCoreApplication::translate|translate|QT_TRANSLATE_NOOP|QT_TR_NOOP)\s*\(\s*(?:\"|QT_TRANSLATE_NOOP)"
)
USER_VISIBLE_RE = re.compile(
    r"\b(?:%s)\s*\(" % "|".join(re.escape(a) for a in CORE_APIS + EXT_APIS)
)
LOG_RE = re.compile(
    r"\b(?:qDebug|qWarning|qCritical|qInfo|qCDebug|qCWarning|qCCritical|QLoggingCategory)\b"
)
MSGBOX_RE = re.compile(
    r"\bQMessageBox::(?:information|warning|critical|question|about)\s*\("
)
STRING_LIT_RE = re.compile(r'"(?:[^"\\\n]|\\.)*"')
HAN_RE = re.compile(r"[\u4e00-\u9fff]")


def strip_comments(text: str) -> tuple[str, list[tuple[int, str]]]:
    """Remove comments string-aware. Returns (stripped_text, comment_han_lines)."""
    out = []
    comment_han = []
    i, n = 0, len(text)
    line = 1
    in_str = False
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if c == "\n":
            line += 1
            out.append(c)
            i += 1
            continue
        if in_str:
            out.append(c)
            if c == "\\" and nxt:
                out.append(nxt)
                i += 2
                continue
            if c == '"':
                in_str = False
            i += 1
            continue
        if c == '"':
            in_str = True
            out.append(c)
            i += 1
            continue
        if c == "/" and nxt == "/":
            j = text.find("\n", i)
            seg = text[i : j if j != -1 else n]
            if HAN_RE.search(seg):
                comment_han.append((line, seg.strip()))
            i = j if j != -1 else n
            continue
        if c == "/" and nxt == "*":
            j = text.find("*/", i)
            seg = text[i : (j + 2) if j != -1 else n]
            if HAN_RE.search(seg):
                comment_han.append((line, seg.strip()[:120]))
            i = (j + 2) if j != -1 else n
            continue
        out.append(c)
        i += 1
    return "".join(out), comment_han


def split_statements(stripped: str) -> list[tuple[int, str]]:
    """Split into statements at ; { } boundaries, keeping the first line no."""
    stmts = []
    buf: list[str] = []
    start_line = 1
    line = 1
    for c in stripped:
        if c == "\n":
            line += 1
        buf.append(c)
        if c in ";{}":
            stmt = "".join(buf).strip()
            if stmt:
                stmts.append((start_line, stmt))
            buf = []
            start_line = line
    tail = "".join(buf).strip()
    if tail:
        stmts.append((start_line, tail))
    return stmts


def literals_in(stmt: str) -> list[str]:
    return STRING_LIT_RE.findall(stmt)


NON_TEXT_RE = re.compile(
    r"://|\.(png|svg|jpe?g|json|css|qss|csv|gpkg|geojson|shp|tiff?|qml|html?|md|txt|qml|qm|ts|py|xml|yaml|yml)\s*$",
    re.I,
)
# Lower-case identifier/resource-key shape ("export_csv", "icons/add.svg",
# "org.sicnu.layer-tree"). Upper-case or punctuation outside this set makes a
# single-word literal UI-copy shaped instead of key-shaped.
RESOURCE_KEY_RE = re.compile(r"[a-z0-9_./:-]+")

# A pure format template ("%1 — %2", "%1/%2") carries no words: every piece of
# content comes from the .arg()/printf arguments, so there is nothing to
# translate and classifying it as untranslated English is a false positive
# (R33-T06: data_manager_panel's pager separator row). The exemption is narrow
# on purpose — one placeholder is required AND the residue must contain no
# letter in ANY script, so "%1 of %2", "3 pages" and "Всего %1" stay in the
# hard_en class.
PLACEHOLDER_RE = re.compile(r"%(?:\d+\$?|\d+\.\d+[a-zA-Z]|[sdufigx])|%%")


def is_pure_format_template(inner: str) -> bool:
    """Placeholders + separators only — no translatable word anywhere."""
    if not PLACEHOLDER_RE.search(inner):
        return False
    residue = PLACEHOLDER_RE.sub(" ", inner)
    # [^\W\d_] = a letter in any script (not a digit, not '_'), which is what
    # makes the exemption script-agnostic instead of Latin+Han only.
    return not re.search(r"[^\W\d_]", residue, re.UNICODE)


HTML_TAG_RE = re.compile(r"<[^>]*>")
C_ESCAPE_RE = re.compile(r"\\.")
MACHINE_KEY_RE = re.compile(r"[A-Za-z0-9_./:@-]+")

# Object-name property access — findChild<T>( "name" ), findChildren<T>( "name" ),
# setObjectName( "name" ) and the objectName() == "name" comparison — stamps or
# matches the widget's objectName, a machine identifier by definition, never
# rendered copy. Narrow on purpose: only the lookup's own argument span is
# exempt, so the same statement's user-visible sink arguments keep their
# classification (the single-statement `if (auto *w = findChild<...>(...)) w->setText(x);`
# idiom).
OBJECT_NAME_CALL_RE = re.compile(r"\b(?:findChild(?:ren)?\s*<[^<>]*>|setObjectName)\s*(?=\()")
OBJECTNAME_EQ_RE = re.compile(r"\bobjectName\s*\(\s*\)\s*==\s*")


def object_name_lookup_spans(stmt: str) -> list[tuple[int, int]]:
    """Spans covering object-name literal arguments inside one statement."""
    spans: list[tuple[int, int]] = []
    for m in OBJECT_NAME_CALL_RE.finditer(stmt):
        start = stmt.find("(", m.end() - 1)
        if start == -1:
            continue
        depth = 0
        for k in range(start, len(stmt)):
            if stmt[k] == "(":
                depth += 1
            elif stmt[k] == ")":
                depth -= 1
                if depth == 0:
                    spans.append((start, k + 1))
                    break
    # `x->objectName() == "name"` — the object name is the literal after ==.
    for m in OBJECTNAME_EQ_RE.finditer(stmt):
        lm = STRING_LIT_RE.search(stmt, m.end())
        if lm:
            spans.append(lm.span())
    return spans


def looks_like_text(lit: str) -> bool:
    """Bare-literal heuristic: ids, paths and resource keys are not UI copy."""
    inner = lit[1:-1]
    if not inner or not inner.strip():
        return False
    # X-UI-02 follow-up: strip shapes that are never UI copy before judging.
    # HTML tags ("<br/>", "<b>%1</b>") are markup — any words inside them are
    # still evaluated after the strip; C escape sequences ("\\n") are control
    # characters, not copy.
    inner = HTML_TAG_RE.sub(" ", inner)
    inner = C_ESCAPE_RE.sub(" ", inner)
    if not inner or not inner.strip():
        return False
    if NON_TEXT_RE.search(inner):
        return False
    if is_pure_format_template(inner):
        return False
    if not re.search(r"[^\W\d_]", inner, re.UNICODE):
        return False
    # Dotted/dashed machine keys ("app.commandPalette", "workbench.visualAnalytics")
    # are command/registry identifiers even when camelCased — the dot or slash
    # is the machine shape; plain capitalized words ("Export") stay flagged.
    if ("." in inner or "/" in inner) and " " not in inner and MACHINE_KEY_RE.fullmatch(inner):
        return False
    if " " in inner:
        return True
    return RESOURCE_KEY_RE.fullmatch(inner) is None


def is_concat(stmt: str, api_pos: int) -> bool:
    """After the API call opening, does the argument involve concatenation?"""
    args = stmt[api_pos:]
    return bool(re.search(r'"\s*(?:<<|\+)|\+\s*"|QString::number\s*\(|QString::arg\s*\(', args))


def classify_file(path: Path) -> dict:
    raw = path.read_text(encoding="utf-8", errors="replace")
    stripped, comment_han = strip_comments(raw)
    counts = {
        "tr_wrapped_en": 0,
        "tr_zh_source": 0,
        "hard_zh": 0,
        "hard_en": 0,
        "fmt_concat": 0,
        "nonui_zh": 0,
        "log_zh": 0,
        "comment_zh": len(comment_han),
    }
    findings: list[dict] = []

    for ln, stmt in split_statements(stripped):
        if LOG_RE.search(stmt):
            lits = literals_in(stmt)
            zh = [x for x in lits if HAN_RE.search(x)]
            if zh:
                counts["log_zh"] += len(zh)
                for x in zh:
                    findings.append({"line": ln, "class": "log_zh", "text": x[:90]})
            continue

        uv = USER_VISIBLE_RE.search(stmt)
        if not uv and MSGBOX_RE.search(stmt):
            # QMessageBox::information(w, "title", "text") — the literal
            # arguments follow the receiver, so treat the whole statement
            # as a user-visible sink.
            uv = MSGBOX_RE.search(stmt)
        has_tr = TR_WRAPPER_RE.search(stmt)
        lits = literals_in(stmt)

        if uv:
            if has_tr:
                for x in lits:
                    if HAN_RE.search(x):
                        counts["tr_zh_source"] += 1
                        findings.append({"line": ln, "class": "tr_zh_source", "text": x[:90]})
                    else:
                        counts["tr_wrapped_en"] += 1
                continue
            concat = is_concat(stmt, uv.end())
            exempt = object_name_lookup_spans(stmt)
            for lm in STRING_LIT_RE.finditer(stmt):
                x = lm.group(0)
                a, b = lm.span()
                if HAN_RE.search(x):
                    counts["hard_zh"] += 1
                    findings.append({"line": ln, "class": "hard_zh", "text": x[:90]})
                elif concat:
                    counts["fmt_concat"] += 1
                    findings.append({"line": ln, "class": "fmt_concat", "text": x[:90]})
                elif looks_like_text(x) and not any(s <= a and b <= e for s, e in exempt):
                    counts["hard_en"] += 1
                    findings.append({"line": ln, "class": "hard_en", "text": x[:90]})
            continue

        # Not a user-visible sink: Chinese literals here are non-UI faces.
        if not has_tr:
            zh = [x for x in lits if HAN_RE.search(x)]
            if zh:
                counts["nonui_zh"] += len(zh)
                for x in zh:
                    findings.append({"line": ln, "class": "nonui_zh", "text": x[:90]})
        else:
            for x in lits:
                if HAN_RE.search(x):
                    counts["tr_zh_source"] += 1
                    findings.append({"line": ln, "class": "tr_zh_source", "text": x[:90]})
                else:
                    counts["tr_wrapped_en"] += 1

    return {"file": str(path), "counts": counts, "findings": findings}


def selftest() -> int:
    import tempfile

    ok = True
    with tempfile.TemporaryDirectory() as td:
        # Constructive positive: bare Chinese into setText must be hard_zh.
        p1 = Path(td) / "pos.cpp"
        p1.write_text(
            'void f() {\n'
            '  label->setText( "批量处理" );\n'
            '  box.setWindowTitle( "导出对话框" );\n'
            '}\n',
            encoding="utf-8",
        )
        r1 = classify_file(p1)
        if not (r1["counts"]["hard_zh"] == 2):
            print(f"SELFTEST FAIL pos: {r1['counts']}")
            ok = False
        # Constructive negative: tr()-wrapped + comments must not be hard_*.
        p2 = Path(td) / "neg.cpp"
        p2.write_text(
            '// 流程图注释中文\n'
            'void f() {\n'
            '  label->setText( tr( "Batch processing" ) );  // 尾注释\n'
            '}\n',
            encoding="utf-8",
        )
        r2 = classify_file(p2)
        if not (
            r2["counts"]["hard_zh"] == 0
            and r2["counts"]["hard_en"] == 0
            and r2["counts"]["tr_wrapped_en"] == 1
            and r2["counts"]["comment_zh"] == 2
        ):
            print(f"SELFTEST FAIL neg: {r2['counts']}")
            ok = False
        # Single-word UI copy is hard_en even without a space; a lower-case
        # identifier/resource key remains exempt.
        p9 = Path(td) / "single_word.cpp"
        p9.write_text(
            'void i() {\n'
            '  label->setText( "Export" );\n'
            '  label->setText( "export_csv" );\n'
            '}\n',
            encoding="utf-8",
        )
        r9 = classify_file(p9)
        if r9["counts"]["hard_en"] != 1:
            print(f"SELFTEST FAIL single_word: {r9['counts']}")
            ok = False
        # Concat: bare literal + number into setText → fmt_concat.
        p3 = Path(td) / "cat.cpp"
        p3.write_text(
            'void f(int n) {\n'
            '  label->setText( "共 " + QString::number( n ) + " 个" );\n'
            '}\n',
            encoding="utf-8",
        )
        r3 = classify_file(p3)
        if r3["counts"]["fmt_concat"] + r3["counts"]["hard_zh"] < 2:
            print(f"SELFTEST FAIL concat: {r3['counts']}")
            ok = False
        # Message-box sink (previously-defined-but-unused MSGBOX_RE path).
        p5 = Path(td) / "box.cpp"
        p5.write_text(
            'void h() {\n'
            '  QMessageBox::warning( this, "错误", "导出失败" );\n'
            '}\n',
            encoding="utf-8",
        )
        r5 = classify_file(p5)
        if r5["counts"]["hard_zh"] < 2:
            print(f"SELFTEST FAIL msgbox: {r5['counts']}")
            ok = False
        # Log exemption.
        p4 = Path(td) / "log.cpp"
        p4.write_text(
            'void g() {\n'
            '  qDebug() << "加载失败" << path;\n'
            '}\n',
            encoding="utf-8",
        )
        r4 = classify_file(p4)
        if r4["counts"]["log_zh"] != 1 or r4["counts"]["hard_zh"] != 0:
            print(f"SELFTEST FAIL log: {r4['counts']}")
            ok = False
        # Pure format template (R33-T06): placeholders + separator carry no
        # English words, so a pager separator row must NOT count as hard_en.
        p6 = Path(td) / "fmt.cpp"
        p6.write_text(
            'void k(QString a, QString b) {\n'
            '  item->setText( 0, QStringLiteral( "%1 — %2" ).arg( a, b ) );\n'
            '}\n',
            encoding="utf-8",
        )
        r6 = classify_file(p6)
        if r6["counts"]["hard_en"] != 0:
            print(f"SELFTEST FAIL fmt_template: {r6['counts']}")
            ok = False
        # ... but a template that also contains words is still untranslated
        # English and must stay hard_en.
        p7 = Path(td) / "fmt_words.cpp"
        p7.write_text(
            'void k2(QString a, QString b) {\n'
            '  item->setText( 0, QStringLiteral( "%1 of %2" ).arg( a, b ) );\n'
            '}\n',
            encoding="utf-8",
        )
        r7 = classify_file(p7)
        if r7["counts"]["hard_en"] != 1:
            print(f"SELFTEST FAIL fmt_words: {r7['counts']}")
            ok = False
        # ... and the residue test is script-agnostic: a Cyrillic template is
        # untranslated copy, not a bare separator.
        p8 = Path(td) / "fmt_cyr.cpp"
        p8.write_text(
            'void k3(int n) {\n'
            '  item->setText( 0, QStringLiteral( "Всего %1" ).arg( n ) );\n'
            '}\n',
            encoding="utf-8",
        )
        r8 = classify_file(p8)
        if r8["counts"]["hard_en"] != 1:
            print(f"SELFTEST FAIL fmt_cyr: {r8['counts']}")
            ok = False
        # Object-name lookups are widget identifiers, not rendered copy: a
        # findChild argument / objectName comparison shares one statement with
        # a user-visible sink (single-statement if) but must not count as
        # hard_en (agent_copilot_dock_widget.cpp "outputsFilterEdit"). The
        # exemption is the lookup's own argument span only: a real copy
        # literal handed to the sink in the same statement still counts.
        p10 = Path(td) / "objname.cpp"
        p10.write_text(
            'void o(const QString &text) {\n'
            '  if ( QLineEdit *filter = panel->findChild<QLineEdit *>( QStringLiteral( "outputsFilterEdit" ) ) )\n'
            '    filter->setText( text );\n'
            '  if ( panel->objectName() == "outputsFilterEdit" )\n'
            '    panel->setText( text );\n'
            '  if ( QLineEdit *other = panel->findChild<QLineEdit *>( QStringLiteral( "outputsFilterEdit" ) ) )\n'
            '    other->setText( "Export" );\n'
            '  for ( QLineEdit *edit : panel->findChildren<QLineEdit *>( QStringLiteral( "outputsFilterEdit" ) ) )\n'
            '    edit->setText( text );\n'
            '}\n',            encoding="utf-8",
        )
        r10 = classify_file(p10)
        if r10["counts"]["hard_en"] != 1:
            print(f"SELFTEST FAIL objname: {r10['counts']}")
            ok = False
        # Placeholder-only templates are exempt in the printf spelling too.
        if not is_pure_format_template( "%s: %d" ) or is_pure_format_template( "x %1" ):
            print("SELFTEST FAIL fmt_printf")
            ok = False
    print("SELFTEST " + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--files", help="file list (one path per line); default: scan list from stdin")
    ap.add_argument("--json", help="write full findings JSON here")
    ap.add_argument("--tsv", help="write per-file counts TSV here")
    ap.add_argument("--gate", help="baseline JSON: fail if hard_zh/hard_en/fmt_concat exceed it")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--auto", action="store_true",
                    help="discover Chinese-containing cpp files via the unified rg command")
    args = ap.parse_args()

    if args.selftest:
        rc = selftest()
        if rc != 0 or not (args.files or args.gate or args.auto):
            return rc

    if args.auto:
        import subprocess
        try:
            out = subprocess.run(
                ["rg", "-l", "[\\x{4e00}-\\x{9fff}]", "src", "-g", "*.cpp"],
                capture_output=True, text=True)
        except FileNotFoundError:
            print("error: --auto requires ripgrep (rg) on PATH", file=sys.stderr)
            return 2
        # rg exits 1 when nothing matches — the burn-down goal state of zero
        # Chinese literals is an empty audit, not a crash.
        if out.returncode not in (0, 1):
            print(f"error: rg exited {out.returncode}: {out.stderr.strip()}", file=sys.stderr)
            return 2
        files = sorted(l.strip() for l in out.stdout.splitlines() if l.strip())
    elif args.files:
        files = [l.strip() for l in Path(args.files).read_text(encoding="utf-8").splitlines() if l.strip()]
    else:
        files = [l.strip() for l in sys.stdin if l.strip()]
    results = [classify_file(Path(f)) for f in files]

    totals = {}
    for r in results:
        for k, v in r["counts"].items():
            totals[k] = totals.get(k, 0) + v

    if args.tsv:
        with open(args.tsv, "w", encoding="utf-8") as out:
            out.write("file\ttr_wrapped_en\ttr_zh_source\thard_zh\thard_en\tfmt_concat\tnonui_zh\tlog_zh\tcomment_zh\n")
            for r in results:
                c = r["counts"]
                out.write(
                    f"{r['file']}\t{c['tr_wrapped_en']}\t{c['tr_zh_source']}\t{c['hard_zh']}\t{c['hard_en']}\t"
                    f"{c['fmt_concat']}\t{c['nonui_zh']}\t{c['log_zh']}\t{c['comment_zh']}\n"
                )
    if args.json:
        Path(args.json).write_text(
            json.dumps({"totals": totals, "files": results}, ensure_ascii=False, indent=1),
            encoding="utf-8",
        )
    if args.gate:
        spec = json.loads(Path(args.gate).read_text(encoding="utf-8"))
        base = spec["phase0_totals"]
        failures = []
        for k in spec.get("must_be_zero", []):
            if totals.get(k, 0) != 0:
                failures.append(f"{k}={totals.get(k, 0)} (steady state must be 0; phase0 {base.get(k)})")
        for k, cap in spec.get("ceilings", {}).items():
            if totals.get(k, 0) > cap:
                failures.append(f"{k}={totals.get(k, 0)} > ceiling {cap}")
        for k, floor in spec.get("floors", {}).items():
            if totals.get(k, 0) < floor:
                failures.append(f"{k}={totals.get(k, 0)} < floor {floor} (extraction surface regressed)")
        # Per-file caps (R6 WP-H, #1392): `allow` maps a repo-relative path to
        # the maximum nonui_zh count that file may carry. The global ceiling
        # alone fails without saying WHERE a new string landed; a file cap
        # localizes the regression and ratchets independently — a migration
        # burn-down lowers the cap in the same PR that removes the strings,
        # and a legitimate domain-data addition requires a visible cap bump.
        # Paths not listed fall under the global ceiling only.
        for path, cap in spec.get("allow", {}).items():
            actual = next(
                (r["counts"].get("nonui_zh", 0) for r in results
                 if Path(r["file"]).as_posix() == str(path)),
                None)
            if actual is None:
                # X-UI-02-P3-5: a file that no longer carries any Chinese at
                # all drops out of the scan — that is the burn-down end state,
                # not a violation. Treat it as nonui_zh=0 so a zero cap (the
                # strictest ratchet) passes cleanly; should Chinese creep back
                # in, the file re-enters the scan and fails against the cap.
                actual = 0
            if actual > cap:
                failures.append(f"nonui_zh[{path}]={actual} > file cap {cap}")
        for k in ("hard_zh", "hard_en", "fmt_concat", "tr_zh_source"):
            if totals.get(k, 0) > base.get(k, 0):
                failures.append(f"{k}={totals.get(k, 0)} > phase0 baseline {base.get(k)}")
        if failures:
            for f in failures:
                print("GATE FAIL:", f)
            return 1
        print("GATE PASS", {k: totals.get(k, 0) for k in sorted(totals)})
    print(
        f"TOTALS tr_wrapped_en={totals.get('tr_wrapped_en', 0)} tr_zh_source={totals.get('tr_zh_source', 0)} hard_zh={totals.get('hard_zh', 0)} "
        f"hard_en={totals.get('hard_en', 0)} fmt_concat={totals.get('fmt_concat', 0)} "
        f"nonui_zh={totals.get('nonui_zh', 0)} log_zh={totals.get('log_zh', 0)} "
        f"comment_zh={totals.get('comment_zh', 0)}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
