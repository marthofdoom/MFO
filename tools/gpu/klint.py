#!/usr/bin/env python3
"""tools/gpu/klint.py -- the kernel subset's lint (gpu-sim-plan.md section 4, slice G2).

Refuses the constructs the subset forbids, everywhere inside native/iaus/kernel/ and inside every function marked MFO_HD anywhere under
native/ and tools/ (the sim's tools/iaus_sim/k/ once G6a adds it). One finding a line: <file>:<line>: <rule>: <code>. Exit 0 = no finding.

A line may carry `// klint-allow(<rule>): <why>` for a deliberate use (KCore.h's own libm forwarding, the device sqrt). The why is required.

  klint.py [--root <repo>]      lint the tree
  klint.py --selftest           every rule fires on a planted defect and stays quiet on its clean twin (exit 0 = the lint works)
"""
import argparse
import os
import re
import sys

# rule -> pattern, matched against code with comments and string literals blanked out
RULES = [
    ("heap", re.compile(r"\bnew\b|(?<!=)(?<!= )\bdelete\b|\b(malloc|calloc|realloc|free|aligned_alloc|hipMalloc|hipFree)\s*\(")),
    ("container", re.compile(r"\bstd::(vector|map|multimap|unordered_map|unordered_multimap|set|multiset|unordered_set|list|forward_list|deque|queue|"
                             r"priority_queue|stack|string|wstring|basic_string|string_view|unique_ptr|shared_ptr|weak_ptr|optional|variant|any|function|"
                             r"thread|mutex|atomic|span|array|bitset|valarray|regex|ostream|istream|stringstream|ostringstream)\b")),
    ("exceptions", re.compile(r"\b(throw|try|catch|noexcept\s*\(\s*false\s*\))\b")),
    ("rtti", re.compile(r"\b(dynamic_cast|typeid)\b")),
    ("virtual", re.compile(r"\bvirtual\b")),
    ("random", re.compile(r"\bstd::(\w+_distribution|mt19937\w*|minstd_rand\w*|default_random_engine|random_device|ranlux\w*|knuth_b|"
                          r"linear_congruential_engine|mersenne_twister_engine|subtract_with_carry_engine|seed_seq)\b|\b(rand|srand|drand48)\s*\(")),
    ("libm", re.compile(r"(?<![\w.:>])(?:std::|::)?(sqrtf?|cbrtf?|hypotf?|expf?|exp2f?|expm1f?|logf?|log2f?|log10f?|log1pf?|powf?|sinf?|cosf?|tanf?|"
                        r"asinf?|acosf?|atanf?|atan2f?|sinhf?|coshf?|tanhf?|fmaf?|erff?|tgammaf?|lgammaf?)\s*\(")),
    ("builtin-math", re.compile(r"\b__builtin_(sqrt|sqrtf|exp|expf|log|logf|pow|powf|sin|sinf|cos|cosf|hypot|hypotf|atan2|atan2f|fma|fmaf)\s*\(")),
    ("long-double", re.compile(r"\blong\s+double\b")),
    ("thread-local", re.compile(r"\bthread_local\b")),
    ("atomic", re.compile(r"\b(atomic\w*|__atomic_\w+|__sync_\w+)\s*\(")),
    ("float-env", re.compile(r"#\s*pragma\s+(float_control|fenv_access|STDC\s+FENV_ACCESS|STDC\s+FP_CONTRACT\s+ON|clang\s+fp\s+contract\s*\(\s*fast)|"
                             r"__FAST_MATH__|ffast-math|\bfesetround\s*\(|\bfesetenv\s*\(")),
    ("io", re.compile(r"\bstd::(cout|cerr|clog|printf|fprintf|puts)\b|(?<![\w:])(printf|fprintf|puts|fputs)\s*\(")),
    ("include", re.compile(r"#\s*include\s*<(vector|map|unordered_map|set|unordered_set|list|deque|queue|stack|string|string_view|functional|memory|"
                           r"random|iostream|sstream|fstream|thread|mutex|atomic|regex|any|variant|optional|span|array|cmath|math\.h|cstdio|stdio\.h|"
                           r"cstdlib|stdlib\.h|exception|stdexcept|typeinfo|new)>")),
]
RULE_NAMES = [r for r, _ in RULES] + ["mutable-static"]
ALLOW = re.compile(r"//\s*klint-allow\(([\w-]+)\)\s*:\s*\S")


def blank(src):
    """Comments and string / char literals -> spaces, newlines kept (line numbers stay). Returns (code, allow-map line -> set of rules)."""
    out, allow, i, n, line = [], {}, 0, len(src), 1
    while i < n:
        c = src[i]
        if src.startswith("//", i):
            j = src.find("\n", i); j = n if j < 0 else j
            m = ALLOW.search(src[i:j])
            if m: allow.setdefault(line, set()).add(m.group(1))
            out.append(" " * (j - i)); i = j; continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2); j = n if j < 0 else j + 2
            seg = src[i:j]; out.append("".join("\n" if ch == "\n" else " " for ch in seg)); line += seg.count("\n"); i = j; continue
        if c in "\"'":
            if c == '"' and re.search(r"R$", src[max(0, i - 1):i]) and src.startswith('"', i):   # raw string R"d(...)d"
                m = re.match(r'"([^(\s]*)\(', src[i:])
                if m:
                    end = src.find(")" + m.group(1) + '"', i); end = n if end < 0 else end + len(m.group(1)) + 2
                    seg = src[i:end]; out.append("".join("\n" if ch == "\n" else " " for ch in seg)); line += seg.count("\n"); i = end; continue
            j = i + 1
            while j < n and src[j] != c and src[j] != "\n":
                j += 2 if src[j] == "\\" else 1
            j = min(n, j + 1); out.append(c + " " * max(0, j - i - 2) + (c if j - i >= 2 else "")); i = j; continue
        if c == "\n": line += 1
        out.append(c); i += 1
    return "".join(out), allow


def mutable_statics(code_line):
    """`static` / `thread_local` variable declarations that are not const or constexpr (a mutable static is a data race across lanes)."""
    hits = []
    for m in re.finditer(r"\bstatic\b", code_line):
        rest = code_line[m.end():]
        term = re.search(r"[;{(=]", rest)
        head = rest[:term.start()] if term else rest
        if re.search(r"\b(const|constexpr|consteval|constinit\s+const)\b", head): continue
        if term and term.group(0) == "(": continue           # a function (static_assert / static_cast never match \bstatic\b)
        hits.append(m.start())
    return hits


def mfo_hd_ranges(code):
    """(start, end) offsets of every MFO_HD function: from the marker to the close of its body (a declaration without a body: to its ';')."""
    spans = []
    for m in re.finditer(r"\bMFO_HD\b", code):
        line_start = code.rfind("\n", 0, m.start()) + 1
        if re.match(r"\s*#\s*define\b", code[line_start:m.start() + 1]): continue
        i, depth, paren = m.end(), 0, 0
        while i < len(code):
            ch = code[i]
            if ch == "(": paren += 1
            elif ch == ")": paren -= 1
            elif ch == ";" and depth == 0 and paren == 0: break
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0: break
            i += 1
        spans.append((m.start(), i + 1))
    return spans


def lint_text(path, src, whole):
    code, allow = blank(src)
    lines = code.split("\n")
    in_scope = [whole] * len(lines)
    if not whole:
        starts = [0]
        for ln in lines: starts.append(starts[-1] + len(ln) + 1)
        import bisect
        for a, b in mfo_hd_ranges(code):
            la, lb = bisect.bisect_right(starts, a) - 1, bisect.bisect_right(starts, b - 1) - 1
            for k in range(la, min(lb, len(lines) - 1) + 1): in_scope[k] = True
    found = []
    for k, ln in enumerate(lines):
        if not in_scope[k]: continue
        if re.match(r"\s*#\s*define\s+MFO_HD\b", ln): continue
        ok = allow.get(k + 1, set())
        for rule, pat in RULES:
            if rule in ok: continue
            m = pat.search(ln)
            if m: found.append((path, k + 1, rule, src.split("\n")[k].strip()[:160]))
        if "mutable-static" not in ok and mutable_statics(ln):
            found.append((path, k + 1, "mutable-static", src.split("\n")[k].strip()[:160]))
    return found


def lint_tree(root):
    kern = os.path.join(root, "native", "iaus", "kernel")
    files, found, nhd = [], [], 0
    for top in ("native", "tools"):
        for d, subs, names in os.walk(os.path.join(root, top)):
            subs[:] = [s for s in subs if s not in ("build", ".git", "__pycache__", "node_modules")]
            for nm in names:
                if nm.endswith((".h", ".hpp", ".cpp", ".cc", ".hip", ".inl")): files.append(os.path.join(d, nm))
    for f in sorted(files):
        if os.path.basename(f).startswith("imgui_impl_win32"): continue   # vendored (CLAUDE.md)
        try: src = open(f, encoding="utf-8", errors="replace").read()
        except OSError: continue
        whole = os.path.commonpath([os.path.abspath(f), kern]) == kern
        if not whole and "MFO_HD" not in src: continue
        if not whole: nhd += len(mfo_hd_ranges(blank(src)[0]))
        found += lint_text(os.path.relpath(f, root), src, whole)
    nk = sum(1 for f in files if os.path.commonpath([os.path.abspath(f), kern]) == kern)
    return found, nk, nhd


# ── self-test: a planted defect per rule (must fire) and its clean twin (must stay quiet) ──
PLANTED = {
    "heap": ("int* p = new int[4];", "int p[4] = {};"),
    "container": ("std::vector<int> v;", "MFO::Kern::InlineVec<int, 4> v;"),
    "exceptions": ("if (x) throw 1;", "if (x) return 1;"),
    "rtti": ("auto* d = dynamic_cast<D*>(b);", "auto* d = static_cast<D*>(b);"),
    "virtual": ("virtual float Score() const;", "float Score() const;"),
    "random": ("std::uniform_real_distribution<float> u(0, 1);", "const float u = K::U01f(K::Draw(s, b, 0, c).v[0]);"),
    "libm": ("const float d = std::sqrt(x);", "const float d = K::Sqrt(x);"),
    "builtin-math": ("const float d = __builtin_sqrtf(x);", "const float d = K::Sqrt(x);"),
    "long-double": ("long double acc = 0;", "double acc = 0;"),
    "thread-local": ("thread_local int n;", "int n = 0;"),
    "atomic": ("atomicAdd(&sum, v);", "sum += v;"),
    "float-env": ("#pragma float_control(precise, off)", "#pragma once"),
    "io": ("printf(\"%f\", x);", "out[0] = x;"),
    "include": ("#include <vector>", "#include <cstdint>"),
    "mutable-static": ("static int calls = 0;", "static constexpr int kCalls = 0;"),
}


def selftest():
    bad = []
    for rule in RULE_NAMES:
        if rule not in PLANTED: bad.append("rule %s has no planted defect" % rule); continue
        dirty, clean = PLANTED[rule]
        got = {r for _, _, r, _ in lint_text("planted", dirty + "\n", True)}
        if rule not in got: bad.append("rule %s did not fire on: %s" % (rule, dirty))
        got = {r for _, _, r, _ in lint_text("clean", clean + "\n", True)}
        if got: bad.append("clean twin of %s fired %s on: %s" % (rule, sorted(got), clean))
        allowed = {r for _, _, r, _ in lint_text("allowed", dirty + "  // klint-allow(%s): planted\n" % rule, True)}
        if rule in allowed: bad.append("klint-allow(%s) did not silence: %s" % (rule, dirty))
        noreason = {r for _, _, r, _ in lint_text("noreason", dirty + "  // klint-allow(%s):\n" % rule, True)}
        if rule not in noreason: bad.append("klint-allow(%s) without a why silenced: %s" % (rule, dirty))
    # scope: an MFO_HD function outside the kernel dir is linted, its non-MFO_HD neighbour is not; comments and strings never fire
    src = ("#define MFO_HD\nint Host() { std::vector<int> v; return 0; }\nMFO_HD inline int Dev(int x) {\n    std::vector<int> v;\n    return x;\n}\n"
           "MFO_HD inline int Ok(int x) { return x; }  // std::vector<int> in a comment\nMFO_HD inline const char* S() { return \"std::vector<int>\"; }\n")
    got = [(ln, r) for _, ln, r, _ in lint_text("scope", src, False)]
    if got != [(4, "container")]: bad.append("MFO_HD scope: expected [(4, 'container')], got %s" % got)
    if lint_text("deleted", "struct A { A(const A&) = delete; };\n", True): bad.append("'= delete' fired the heap rule")
    for b in bad: print("klint selftest FAIL: " + b)
    if not bad: print("klint selftest PASS: %d rules, each fires on its planted defect, its clean twin is quiet, allow needs a why; MFO_HD scope ok" % len(RULE_NAMES))
    return 0 if not bad else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..")))
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest: return selftest()
    found, nk, nhd = lint_tree(a.root)
    for f, ln, r, t in found: print("%s:%d: %s: %s" % (f, ln, r, t))
    print("klint: %d findings over %d kernel files and %d MFO_HD functions elsewhere" % (len(found), nk, nhd))
    return 0 if not found else 1


if __name__ == "__main__":
    sys.exit(main())
