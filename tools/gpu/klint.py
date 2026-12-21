#!/usr/bin/env python3
"""tools/gpu/klint.py -- the kernel subset's lint (gpu-sim-plan.md section 4, slice G2).

Refuses the constructs the subset forbids, everywhere inside native/iaus/kernel/ and inside every function marked MFO_HD anywhere under
native/ and tools/ (the sim's tools/iaus_sim/k/ once G6a adds it). One finding a line: <file>:<line>: <rule>: <code>. Exit 0 = no finding.

A line may carry `// klint-allow(<rule>): <why>` for a deliberate use (KCore.h's own libm forwarding, the device sqrt). The why is required.

Three rules look past the line (G2 review F2; list-size G4c1, MFO-B1004):
  mutable-global  a variable declared at namespace scope that is not constexpr / top-level const (one copy every lane races on, like a
                  mutable static): in kernel files every such variable, elsewhere the __device__ / __managed__ / __constant__ ones.
  hd-call         an MFO_HD body may call only MFO_HD functions (collected over the whole linted tree, K:: included), language
                  keywords and casts, fundamental-type conversions and __builtin_bit_cast. A host-only helper called from device code is
                  caught here even where hipcc emits no device code for it. A QUALIFIED call (Kernel::Score, In::Off, std::numeric_limits<
                  float>::max, the parenthesised (std::max)(a, b) too) resolves to the scope it names: it passes only if an MFO_HD function of
                  that name is declared in a namespace / class whose path ends with the qualifier, so Host::Score fails although Kernel::Score
                  exists (MFO-B990). std::max / clamp and std::numeric_limits<T>::... pass (constexpr: host and device). Not calls of a
                  function, so they pass: a lambda bound in the body (auto g = [...]), a parameter (a functor: function pointers are their own
                  rule), a type's construction or functional cast (T(0), Pod(x): the linted files' struct / class / enum / using names and the
                  template's type parameters; hipcc itself refuses a host-only constructor on the device) and a direct-initialised declaration
                  (Pod p(x)). An UNQUALIFIED call is still name-based, not overload-resolved: a host function that shares its name with an
                  MFO_HD one is not seen (accepted: the kernel folder keeps one name per function; host adapters of the same name live in
                  another namespace, and a kernel body calls them only qualified, which fails).
  list-size       a `.size()` (or `->size()`) inside an MFO_HD function TEMPLATED OVER A CONTRACT (its template head names a
                  `...Contract` concept or `KList`): such a body runs on the host's std::vector (size() is size_t) and on a view's KSpan (size()
                  is int), so its answer would differ in type per instantiation (kernel/KSnap.h LISTS). Read the list by range-for, begin() /
                  end() and empty(). A non-template MFO_HD body over a KSpan of its own may call size() (KPrune TopFoesInto, KPick).

  klint.py [--root <repo>]      lint the tree
  klint.py --selftest           every rule fires on its planted defects and stays quiet on their clean twins (exit 0 = the lint works)
"""
import argparse
import bisect
import os
import re
import sys

# rule -> pattern, matched against code with comments and string literals blanked out
RULES = [
    ("heap", re.compile(r"\bnew\b|(?<!=)(?<!= )\bdelete\b|\b(malloc|calloc|realloc|free|aligned_alloc|hipMalloc|hipFree)\s*\(")),
    ("container", re.compile(r"\bstd::(vector|map|multimap|unordered_map|unordered_multimap|set|multiset|unordered_set|list|forward_list|deque|queue|"
                             r"priority_queue|stack|string|wstring|basic_string|string_view|unique_ptr|shared_ptr|weak_ptr|optional|variant|any|function|"
                             r"thread|mutex|atomic|span|bitset|valarray|regex|ostream|istream|stringstream|ostringstream)\b")),
    ("exceptions", re.compile(r"\b(throw|try|catch|noexcept\s*\(\s*false\s*\))\b")),
    ("rtti", re.compile(r"\b(dynamic_cast|typeid)\b")),
    ("virtual", re.compile(r"\bvirtual\b")),
    ("random", re.compile(r"\bstd::(\w+_distribution|mt19937\w*|minstd_rand\w*|default_random_engine|random_device|ranlux\w*|knuth_b|"
                          r"linear_congruential_engine|mersenne_twister_engine|subtract_with_carry_engine|seed_seq)\b|\b(rand|srand|drand48)\s*\(")),
    ("libm", re.compile(r"(?<![\w.:>])(?:std::|::)?(sqrtf?|cbrtf?|hypotf?|expf?|exp2f?|expm1f?|logf?|log2f?|log10f?|log1pf?|powf?|sinf?|cosf?|tanf?|"
                        r"asinf?|acosf?|atanf?|atan2f?|sinhf?|coshf?|tanhf?|fmaf?|erff?|tgammaf?|lgammaf?)\s*\(")),
    # every __builtin_ except the bit / control ones that do no floating-point arithmetic: a builtin math form is the compiler's own
    # lowering (__builtin_sqrtf is the fast v_sqrt_f32 on gfx1101: the G0 trap). __builtin_amdgcn_* is device-intrinsic's.
    ("builtin-math", re.compile(r"\b__builtin_(?!(?:bit_cast|memcpy|memset|memcmp|expect|expect_with_probability|unreachable|assume|trap|"
                                r"is_constant_evaluated|constant_p|offsetof|launder|addressof|assume_aligned|clz\w*|ctz\w*|popcount\w*|"
                                r"bswap\w*|ffs\w*|parity\w*|add_overflow|sub_overflow|mul_overflow|LINE|FILE|FUNCTION|COLUMN|amdgcn_\w+)\b)\w+\s*\(")),
    # the device's fast / approximate intrinsics and its math library's internals (G2 review F2): never the host's bits. CUDA-style fast
    # forms (__expf, __sinf, __fdividef, __frsqrt_rn, __fmul_rz ...), __builtin_amdgcn_*, __ocml_* / __ockl_* / __nv_*, and the device-only
    # libm names (rsqrt, sincos, exp10, norm ...)
    ("device-intrinsic", re.compile(r"(?<!\w)__(?:(?:exp|exp2|exp10|log|log2|log10|pow|sin|cos|tan|sincos|sqrt|rsqrt|rcp|saturate|hypot|fdivide)\w*|"
                                    r"[fd](?:add|sub|mul|div|rcp|sqrt|rsqrt|ma)f?_\w*)\s*\(|"
                                    r"\b__builtin_amdgcn_\w+|\b__(?:ocml|ockl|nv)_\w+|"
                                    r"(?<![\w.:>])(?:std::|::)?(?:rsqrtf?|rcbrtf?|rhypotf?|sincosf?|sincospif?|sinpif?|cospif?|exp10f?|norm3df|norm4df|"
                                    r"rnorm\w*|normf|fdividef)\s*\(")),
    ("long-double", re.compile(r"\blong\s+double\b")),
    ("thread-local", re.compile(r"\bthread_local\b")),
    ("atomic", re.compile(r"\b(atomic\w*|__atomic_\w+|__sync_\w+)\s*\(")),
    ("float-env", re.compile(r"#\s*pragma\s+(float_control|fenv_access|fp_contract|STDC\s+FENV_ACCESS|STDC\s+FP_CONTRACT\s+ON|clang\s+fp\b|"
                             r"clang\s+optimize\b|GCC\s+(optimize|target|push_options)\b|omp\b|loop\b)|"
                             r"__attribute__\s*\(\(\s*(optimize|target)\b|"
                             r"__FAST_MATH__|ffast-math|\bfesetround\s*\(|\bfesetenv\s*\(")),
    # a pointer to function or member function (plan: enum dispatch; a device indirect call is its own code object and a host function's
    # address means nothing there): int (*fp)(int), void (*)(), R (C::*pm)(A), and a call through one, (*fp)(x)
    ("function-pointer", re.compile(r"\(\s*(?:\w+\s*::\s*)*\*\s*(?:const\s+)?\w*\s*\)\s*\(")),
    ("io", re.compile(r"\bstd::(cout|cerr|clog|printf|fprintf|puts)\b|(?<![\w:])(printf|fprintf|puts|fputs)\s*\(")),
    # G5a: a standard sort may allocate, is not constexpr and its order of equal elements is the library's: kernel/KList.h has the kernel's own
    ("std-algo", re.compile(r"(?<![\w.>])(?:std\s*::\s*)(?:ranges\s*::\s*)?(sort|stable_sort|partial_sort|partial_sort_copy|nth_element|stable_partition|partition|"
                            r"push_heap|pop_heap|make_heap|sort_heap|inplace_merge)\s*\(")),
    # MFO-B1016: hipcc's own std::min returns the SECOND operand on a tie or a NaN, libstdc++ and MSVC the first: K::Min (kernel/KCore.h). std::max agrees
    ("std-min", re.compile(r"\bstd\s*::\s*(?:ranges\s*::\s*)?(?:min|minmax|min_element)\b")),
    ("include", re.compile(r"#\s*include\s*<(vector|map|unordered_map|set|unordered_set|list|deque|queue|stack|string|string_view|functional|memory|"
                           r"random|iostream|sstream|fstream|thread|mutex|atomic|regex|any|variant|optional|span|cmath|math\.h|cstdio|stdio\.h|"
                           r"cstdlib|stdlib\.h|exception|stdexcept|typeinfo|new)>")),
]
RULE_NAMES = [r for r, _ in RULES] + ["mutable-static", "mutable-global", "hd-call", "list-size"]
ALLOW = re.compile(r"//\s*klint-allow\(([\w-]+)\)\s*:\s*\S")
# calls an MFO_HD body may make besides MFO_HD functions: keywords that take parentheses, casts, fundamental-type conversions
HD_CALL_OK = set("if for while switch return sizeof alignof alignas decltype noexcept static_cast reinterpret_cast const_cast static_assert constexpr consteval "
                 "requires defined operator __builtin_bit_cast float double int unsigned signed long short char bool void auto wchar_t char8_t "
                 "char16_t char32_t".split())
HD_INT_TYPE = re.compile(r"u?int(8|16|32|64)_t|u?intptr_t|size_t|ptrdiff_t")
OWN_RULE_CALLS = [p for r, p in RULES if r in ("libm", "builtin-math", "device-intrinsic", "atomic", "random", "heap", "io")]


def is_digit_separator(src, i):
    """src[i] is a ' inside a numeric literal (1'000, 0xFF'FF): the run of literal characters before it starts with a digit or '.' that no
    word character precedes, and a hex digit follows. u8'a' stays a character literal: its run starts at the 8, which the u precedes."""
    if i + 1 >= len(src) or src[i + 1] not in "0123456789abcdefABCDEF": return False
    j = i
    while j > 0 and (src[j - 1].isalnum() or src[j - 1] in "'."): j -= 1
    if j == i or not (src[j].isdigit() or src[j] == "."): return False
    return j == 0 or not (src[j - 1].isalnum() or src[j - 1] == "_")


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
        if c == "'" and is_digit_separator(src, i):   # a C++14 digit separator, not a character literal (it must not blank the line)
            out.append(c); i += 1; continue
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


def immutable(head):
    """The declared object itself is read-only: constexpr, or const at the top level. `const float* p` is a MUTABLE pointer to const data:
    with a * in the declarator, const must follow the last * (a reference is never reseated: const before the & counts)."""
    if re.search(r"\b(constexpr|consteval)\b", head): return True
    h = re.sub(r"<[^<>]*>", " ", re.sub(r"<[^<>]*>", " ", head))   # template arguments (two levels) say nothing about the object
    star, amp = h.rfind("*"), h.rfind("&")
    if star >= 0 and star > amp: return re.search(r"\bconst\b", h[star:]) is not None
    return re.search(r"\bconst\b", h) is not None


def mutable_statics(code_line):
    """`static` variable declarations that are not constexpr or top-level const (a mutable static is a data race across lanes)."""
    hits = []
    for m in re.finditer(r"\bstatic\b", code_line):
        rest = code_line[m.end():]
        term = re.search(r"[;{(=]", rest)
        head = rest[:term.start()] if term else rest
        if term and term.group(0) == "(": continue           # a function (static_assert / static_cast never match \bstatic\b)
        if immutable(head): continue
        hits.append(m.start())
    return hits


NS_SKIP = re.compile(r"(using|typedef|namespace|static_assert|friend|struct|class|union|enum|concept|requires|template)\b")
DEVICE_VAR = re.compile(r"\b__(device|managed|constant)__\b")


def strip_template_heads(h):
    """`template <...>` prefixes and [[attributes]] off a declaration head (balanced angle brackets)."""
    h = re.sub(r"\[\[[^\]]*\]\]", " ", h)
    while True:
        m = re.match(r"\s*template\s*<", h)
        if not m: return h
        i, depth = m.end(), 1
        while i < len(h) and depth:
            depth += {"<": 1, ">": -1}.get(h[i], 0); i += 1
        h = h[i:]


def ns_scope_vars(code):
    """(offset, head) of every VARIABLE declared at namespace scope, outside every function and class body (a namespace-scope mutable
    variable is one copy every lane of a kernel races on, the same as a mutable static). Preprocessor lines are ignored. Known blind spot:
    `struct S { ... } g;` (the declarator after a class body) is not seen."""
    pp = re.sub(r"(?m)^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", lambda m: re.sub(r"[^\n]", " ", m.group(0)), code)
    out, stack, start, paren = [], [], 0, 0

    def judge(a, b):
        h = pp[a:b]
        t = strip_template_heads(h)
        lead = a + (len(h) - len(t)) + (len(t) - len(t.lstrip()))
        t = t.strip()
        if not t or NS_SKIP.match(t) or re.match(r"extern\s*\"\s*\"", t) or re.search(r"\boperator\b", t): return
        depth, eq = 0, -1
        for k, ch in enumerate(t):
            if ch == "(": depth += 1
            elif ch == ")": depth -= 1
            elif ch == "=" and depth == 0 and (k + 1 >= len(t) or t[k + 1] != "=") and (k == 0 or t[k - 1] not in "=!<>+-*/%&|^"):
                eq = k; break
        lhs = t if eq < 0 else t[:eq]
        if "(" in lhs: return                                                        # a function (a function pointer: its own rule)
        if not re.fullmatch(r"(?:[\w:<>,*&\s]|\[[^\]]*\])+", lhs): return            # an expression, not a declaration
        if len(re.findall(r"[A-Za-z_]\w*", re.sub(r"\[[^\]]*\]", " ", lhs))) < 2: return   # a lone name: a leftover, not a declaration
        if immutable(lhs): return
        out.append((lead, lhs.strip()))

    for i, ch in enumerate(pp):
        if ch == "(": paren += 1; continue
        if ch == ")": paren -= 1; continue
        if paren > 0: continue
        at_ns = all(k == "ns" for k in stack)
        if ch == "{":
            if at_ns:
                head = pp[start:i]
                if re.search(r"\bnamespace\b", head) or re.search(r"\bextern\s*\"\s*\"\s*$", head):
                    stack.append("ns"); start = i + 1; continue
                core = strip_template_heads(head).strip()
                if "=" in head or (")" not in head and core and not NS_SKIP.match(core)):
                    judge(start, i)                                                  # int g[2] = {1, 2} / int g{0}
            stack.append("other"); continue
        if ch == "}":
            if stack: stack.pop()
            if all(k == "ns" for k in stack): start = i + 1
            continue
        if ch == ";" and at_ns:
            judge(start, i); start = i + 1
    return out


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


CONTRACT_HEAD = re.compile(r"\btemplate\s*<[^{};]*?(Contract\b|\bKList\b)|\brequires\b[^{};]*?(Contract\b|\bKList\b)")
LIST_SIZE = re.compile(r"(\.|->)\s*size\s*\(\s*\)")


def contract_templated(code, a):
    """True when the MFO_HD function at offset a has a template head (or a requires clause) naming a contract concept or KList: the text
    between the previous ';' / '{' / '}' and the marker."""
    k = max(code.rfind(";", 0, a), code.rfind("{", 0, a), code.rfind("}", 0, a))
    return bool(CONTRACT_HEAD.search(code[k + 1:a]))


def list_sizes(code):
    """Offsets of every .size() inside an MFO_HD function templated over a contract (rule list-size)."""
    out = []
    for a, b in mfo_hd_ranges(code):
        if not contract_templated(code, a): continue
        out += [a + m.start() for m in LIST_SIZE.finditer(code[a:b])]
    return out


def hd_body(code, a, b):
    """Offset of the MFO_HD function's body '{' (after the parameter list and any member-initializer list), or -1 for a declaration."""
    paren = 0
    for i in range(a, b):
        ch = code[i]
        if ch == "(": paren += 1
        elif ch == ")": paren -= 1
        elif ch == "{" and paren == 0: return i
    return -1


def scopes(code):
    """(open, close, components) of every brace block: a namespace adds its name(s) (`namespace A::B` both, an anonymous one none), a
    struct / class / union its name; every other block (a function body, an enum, an initializer) adds nothing."""
    out, stack, last = [], [], 0
    for i, ch in enumerate(code):
        if ch == "{":
            head = code[last:i]
            comps = []
            m = re.search(r"\bnamespace\s+([A-Za-z_][\w:]*)?\s*$", head)
            if m:
                comps = [c for c in (m.group(1) or "").split("::") if c]
            elif "(" not in head and not re.search(r"\benum\b", head):
                k = re.findall(r"\b(?:struct|class|union)\s+(?:alignas\s*\([^)]*\)\s*)?([A-Za-z_]\w*)", head)
                if k: comps = [k[-1]]
            stack.append((i, comps)); last = i + 1
        elif ch == "}":
            if stack:
                o, comps = stack.pop(); out.append((o, i, comps))
            last = i + 1
        elif ch == ";":
            last = i + 1
    return out


def path_at(scs, off):
    return tuple(c for o, e, comps in sorted(scs) if o < off < e for c in comps)


def hd_decls(code):
    """(name, scope path) of the MFO_HD functions a file declares or defines. A constructor (its name is its class's) is recorded at the
    class's own scope, so `detail::In(x)` resolves like `detail::Score(x)`."""
    scs, out = scopes(code), []
    for a, b in mfo_hd_ranges(code):
        head = code[a:b]; k = head.find("(")
        ids = re.findall(r"[A-Za-z_]\w*", head[:k] if k >= 0 else "")
        if not ids: continue
        path = path_at(scs, a)
        if path and path[-1] == ids[-1]: path = path[:-1]
        out.append((ids[-1], path))
    return out


def hd_names(code):
    """Names of the MFO_HD functions a file defines or declares (constructors by their class name)."""
    return {n for n, _ in hd_decls(code)}


TYPE_DECL = re.compile(r"\b(?:struct|class|union|enum(?:\s+class|\s+struct)?|typename)\s+(?:alignas\s*\([^)]*\)\s*)?([A-Za-z_]\w*)|"
                       r"\busing\s+([A-Za-z_]\w*)\s*=")


def type_names(code):
    """Every type a file names (struct / class / union / enum, a `using X =` alias, a template's type parameter): `T(0)` or `Pod(x)` on one
    of them is a functional cast or a construction, not a call (hipcc itself refuses a host-only constructor on the device)."""
    return {m.group(1) or m.group(2) for m in TYPE_DECL.finditer(code)}


CALL = re.compile(r"(?<![\w])((?:[A-Za-z_]\w*\s*::\s*)*)([A-Za-z_]\w*)\s*(?:<[\w\s:,*&]*(?:<[\w\s:,*&]*>[\w\s:,*&]*)*>)?\s*\(")
PCALL = re.compile(r"\(\s*(::\s*)?((?:[A-Za-z_]\w*\s*::\s*)*)([A-Za-z_]\w*)\s*\)\s*\(")   # (std::min)(a, b): the parenthesised name form
QUAL_BACK = re.compile(r"((?:[A-Za-z_]\w*\s*(?:<[^<>;{}()]*(?:<[^<>;{}()]*>[^<>;{}()]*)*>)?\s*::\s*)+)$")   # a qualifier with template args
EXPR_KEYWORDS = set("return else case co_return co_yield throw do not and or new delete sizeof typeid".split())
STD_OK = {"max", "clamp"}   # std:: names an MFO_HD body may call (constexpr: host and device); std::numeric_limits<T>::... too


def params_of(code, a, body):
    """Parameter names of the MFO_HD function at a (its first parameter list), and the type parameters of a template head just before it."""
    names = set()
    k = code.find("(", a, body)
    if k >= 0:
        depth, j, start, parts = 0, k, k + 1, []
        while j < body:
            ch = code[j]
            if ch in "(<[": depth += 1
            elif ch in ")>]":
                depth -= 1
                if depth == 0: parts.append(code[start:j]); break
            elif ch == "," and depth == 1: parts.append(code[start:j]); start = j + 1
            j += 1
        for p in parts:
            p = p.split("=")[0]
            ids = re.findall(r"[A-Za-z_]\w*", re.sub(r"\[[^\]]*\]", " ", p))
            if len(ids) >= 2: names.add(ids[-1])
    pre = code[max(0, a - 400):a]
    m = re.search(r"template\s*<([^;{}]*)>\s*$", pre)
    if m: names |= set(re.findall(r"\b(?:class|typename)\s+([A-Za-z_]\w*)", m.group(1)))
    return names


def qualifier_of(code, body, start, qual, back=True):
    """The call's qualifier as components (template arguments dropped). With back, the part a CALL match could not see is recovered
    backwards (std::numeric_limits<float>::max: the match starts at max). A leading '::' (the global scope) is the component ''."""
    if back:
        pre = code[max(body, start - 160):start]
        mm = QUAL_BACK.search(pre)
        if mm:
            qual = mm.group(1) + qual; pre = pre[:mm.start()]
        if re.search(r"(?<![\w>:])::\s*$", pre): qual = "::" + qual
    glob = qual.lstrip().startswith("::")
    q = re.sub(r"<[^<>]*(?:<[^<>]*>[^<>]*)*>", "", qual)
    comps = [c for c in re.split(r"\s*::\s*", q.strip()) if c]
    return ([""] if glob else []) + comps


def hd_calls(code, hd, types):
    """(offset, callee) of every call in an MFO_HD body to something that is not MFO_HD (see the module doc). hd: name -> set of scope
    paths of the MFO_HD declarations of that name (the whole linted tree)."""
    bad = []
    for a, b in mfo_hd_ranges(code):
        body = hd_body(code, a, b)
        if body < 0: continue
        local = params_of(code, a, body) | set(re.findall(r"\bauto\s*&?\s*([A-Za-z_]\w*)\s*=\s*\[", code[body:b]))
        hits = [(m.start(), m.group(1) or "", m.group(2), False) for m in CALL.finditer(code, body, b)]
        hits += [(m.start(), (m.group(1) or "") + (m.group(2) or ""), m.group(3), True) for m in PCALL.finditer(code, body, b)]
        for off, qual, name, paren in hits:
            if name in HD_CALL_OK or HD_INT_TYPE.fullmatch(name): continue
            end = code.find("(", off + (1 if paren else 0))
            if any(p.search(code, off, end + 1) for p in OWN_RULE_CALLS): continue   # a libm / builtin / intrinsic call: its own rule says so
            comps = qualifier_of(code, body, off, qual, back=not paren)
            if not comps:
                if name in local or name in types: continue                 # a lambda / functor parameter, a functional cast or construction
                prev = re.search(r"([A-Za-z_]\w*)\s*$", code[max(body, off - 80):off])
                if not paren and prev and prev.group(1) not in EXPR_KEYWORDS and not HD_INT_TYPE.fullmatch(prev.group(1)) and prev.group(1) not in HD_CALL_OK:
                    continue                                                 # `Pod p(x);`: a direct-initialised declaration, not a call
                if name in hd: continue                                      # unqualified: by name (the module doc's accepted limit)
            else:
                if comps == ["std"] and name in STD_OK: continue
                if len(comps) >= 2 and comps[0] == "std" and comps[1] == "numeric_limits": continue
                if name in types: continue                                  # a qualified type's construction, Kern::Pod(x)
                want = tuple(c for c in comps if c)
                if any(p[len(p) - len(want):] == want for p in hd.get(name, ())) and (comps[0] != "" or any(p == want for p in hd.get(name, ()))):
                    continue                                                 # qualified: an MFO_HD declaration in a scope the qualifier names
            bad.append((off, ("::".join(comps) + "::" if comps else "") + name))
    return bad


def lint_text(path, src, whole, hd=None, types=None):
    code, allow = blank(src)
    lines = code.split("\n")
    starts = [0]
    for ln in lines: starts.append(starts[-1] + len(ln) + 1)
    line_of = lambda off: bisect.bisect_right(starts, off) - 1
    in_scope = [whole] * len(lines)
    if not whole:
        for a, b in mfo_hd_ranges(code):
            la, lb = line_of(a), line_of(b - 1)
            for k in range(la, min(lb, len(lines) - 1) + 1): in_scope[k] = True
    raw = src.split("\n")
    found = []
    for k, ln in enumerate(lines):
        if not in_scope[k]: continue
        if re.match(r"\s*#\s*define\s+MFO_HD\b", ln): continue
        ok = allow.get(k + 1, set())
        for rule, pat in RULES:
            if rule in ok: continue
            m = pat.search(ln)
            if m: found.append((path, k + 1, rule, raw[k].strip()[:160]))
        if "mutable-static" not in ok and mutable_statics(ln):
            found.append((path, k + 1, "mutable-static", raw[k].strip()[:160]))
    for off, head in ns_scope_vars(code):
        if not whole and not DEVICE_VAR.search(head): continue
        k = line_of(off)
        if "mutable-global" in allow.get(k + 1, set()): continue
        found.append((path, k + 1, "mutable-global", raw[k].strip()[:160]))
    if hd is None:
        hd = {}
        for n, p in hd_decls(code): hd.setdefault(n, set()).add(p)
    for off, callee in hd_calls(code, hd, type_names(code) if types is None else types):
        k = line_of(off)
        if "hd-call" in allow.get(k + 1, set()): continue
        found.append((path, k + 1, "hd-call", ("calls %s: " % callee) + raw[k].strip()[:140]))
    for off in list_sizes(code):
        k = line_of(off)
        if "list-size" in allow.get(k + 1, set()): continue
        found.append((path, k + 1, "list-size", raw[k].strip()[:160]))
    found.sort(key=lambda f: f[1])
    return found


def source_files(root):
    files = []
    for top in ("native", "tools"):
        for d, subs, nms in os.walk(os.path.join(root, top)):
            subs[:] = [s for s in subs if s not in ("build", ".git", "__pycache__", "node_modules")]
            for nm in nms:
                if nm.endswith((".h", ".hpp", ".cpp", ".cc", ".hip", ".inl")) and not nm.startswith("imgui_impl_win32"):   # vendored (CLAUDE.md)
                    files.append(os.path.join(d, nm))
    return sorted(files)


def lint_tree(root):
    kern = os.path.abspath(os.path.join(root, "native", "iaus", "kernel"))
    is_kern = lambda f: os.path.commonpath([os.path.abspath(f), kern]) == kern
    todo = []
    for f in source_files(root):
        try: src = open(f, encoding="utf-8", errors="replace").read()
        except OSError: continue
        if is_kern(f) or "MFO_HD" in src or DEVICE_VAR.search(src): todo.append((f, src, is_kern(f)))
    hd, types = {}, set()
    for _, src, _ in todo:                                            # every MFO_HD function in the tree (name -> its scopes): the callees an
        code = blank(src)[0]                                          # MFO_HD body may use; every type the linted files name
        for n, p in hd_decls(code): hd.setdefault(n, set()).add(p)
        types |= type_names(code)
    found, nhd = [], 0
    for f, src, whole in todo:
        if not whole: nhd += len(mfo_hd_ranges(blank(src)[0]))
        found += lint_text(os.path.relpath(f, root), src, whole, hd, types)
    return found, sum(1 for _, _, w in todo if w), nhd


# ── self-test: planted defects per rule (each must fire) and their clean twins (must stay quiet) ──
# Snippets sit inside a host function body ("{}" below) unless the rule is about namespace scope or MFO_HD bodies.
PLANTED = {
    "heap": [("int* p = new int[4];", "int p[4] = {};")],
    "container": [("std::vector<int> v;", "MFO::Kern::InlineVec<int, 4> v;"),
                  ("std::span<int> v;", "std::array<int, 4> v{};"),   # G5a: std::array is plain data, allowed
                  ("const int n = 1'000; std::vector<int> v;", "const int n = 1'000; MFO::Kern::InlineVec<int, 4> v;")],   # a digit separator
    "exceptions": [("if (x) throw 1;", "if (x) return 1;")],
    "rtti": [("auto* d = dynamic_cast<D*>(b);", "auto* d = static_cast<D*>(b);")],
    "virtual": [("virtual float Score() const;", "float Score() const;")],
    "random": [("std::uniform_real_distribution<float> u(0, 1);", "const float u = K::U01f(K::Draw(s, b, 0, c).v[0]);")],
    "libm": [("const float d = std::sqrt(x);", "const float d = K::Sqrt(x);")],
    "builtin-math": [("const float d = __builtin_sqrtf(x);", "const float d = K::Sqrt(x);"),
                     ("const float d = __builtin_expf(x);", "const float d = K::Exp(x);"),
                     ("const double d = __builtin_ldexp(x, 3);", "const std::uint32_t b = __builtin_bit_cast(std::uint32_t, x);")],
    "device-intrinsic": [("const float e = __expf(x);", "const float e = K::Exp(x);"),
                         ("const float q = __fdividef(a, b);", "const float q = a / b;"),
                         ("const float r = rsqrtf(x);", "const float r = 1.0f / K::Sqrt(x);"),
                         ("const float r = __frsqrt_rn(x);", "const float r = 1.0f / K::Sqrt(x);"),
                         ("const float m = __fmul_rz(a, b);", "const float m = a * b;"),
                         ("const float r = __fmaf_rn(a, b, c);", "const float r = a * b + c;"),     # MFO-B989: the float fma forms
                         ("const float r = __fmaf_rd(a, b, c);", "const float r = a * b + c;"),
                         ("const double r = __fma_rz(a, b, c);", "const double r = a * b + c;"),
                         ("const float s = __sinf(x);", "const float s = K::Sin(x);"),
                         ("const float r = __builtin_amdgcn_rcpf(x);", "const float r = 1.0f / x;"),
                         ("const float e = __ocml_exp_f32(x);", "const float e = K::Exp(x);"),
                         ("sincosf(x, &s, &c);", "s = K::Sin(x); c = K::Cos(x);")],
    "long-double": [("long double acc = 0;", "double acc = 0;")],
    "thread-local": [("thread_local int n;", "int n = 0;")],
    "atomic": [("atomicAdd(&sum, v);", "sum += v;")],
    "float-env": [("#pragma float_control(precise, off)", "#pragma once"),
                  ("#pragma GCC optimize(\"O3\")", "#pragma once"),
                  ("#pragma clang fp contract(on)", "#pragma once"),
                  ("#pragma clang fp reassociate(on)", "#pragma once"),
                  ("#pragma omp simd reduction(+ : s)", "#pragma once"),
                  ("__attribute__((optimize(\"fast-math\"))) float F(float x);", "float F(float x);")],
    "function-pointer": [("int (*fp)(int) = nullptr;", "const int which = 0;"),
                         ("using Fn = void (*)(float);", "using Index = int;"),
                         ("return (*fp)(x);", "return Eval(which, x);"),
                         ("float (Body::*pm)(float) = nullptr;", "const int member = 0;")],
    "io": [("printf(\"%f\", x);", "out[0] = x;")],
    "std-algo": [("std::sort(v, v + n, less);", "MFO::Kern::Sort(v, n, less);"),
                 ("std::stable_sort(v, v + n, less);", "MFO::Kern::StableSort(v, n, less);"),
                 ("std::partial_sort(v, v + 1, v + n, less);", "MFO::Kern::Sort(v, n, less);"),
                 ("std::stable_partition(v, v + n, keep);", "MFO::Kern::StablePartition(v, n, tmp, keep);"),
                 ("std::push_heap(v, v + n, less);", "MFO::Kern::HeapPush(v, n, less);"),
                 ("std::pop_heap(v, v + n, less);", "MFO::Kern::HeapPop(v, n, less);"),
                 ("std::nth_element(v, v + 1, v + n, less);", "MFO::Kern::Sort(v, n, less);")],
    "include": [("#include <vector>", "#include <cstdint>"), ("#include <span>", "#include <array>"), ("#include <list>", "#include <utility>")],
    "mutable-static": [("static int calls = 0;", "static constexpr int kCalls = 0;"),
                       ("static const float* p = nullptr;", "static const float* const p = nullptr;")],
    "mutable-global": [("int g = 0;", "constexpr int g = 0;"),
                       ("inline int g = 0;", "inline constexpr int g = 0;"),
                       ("__device__ float g;", "__device__ const float g = 0.0f;"),
                       ("extern int g;", "extern const int g;"),
                       ("int g{0};", "constexpr int g{0};"),
                       ("const float* p = nullptr;", "const float* const p = nullptr;"),
                       ("namespace N { float table[4] = {}; }", "namespace N { constexpr float table[4] = {}; }")],
    "hd-call": [("MFO_HD inline float F(float x) { return HostHelper(x); }",
                 "MFO_HD inline float G(float x) { return x; } MFO_HD inline float F(float x) { return G(x); }"),
                ("MFO_HD inline float F(float x) { return Util::Scale(x); }",
                 "MFO_HD inline float F(float x) { return static_cast<float>(static_cast<int>(x)); }"),
                # MFO-B990: a qualified name resolves to the scope it names: Host::Score is not Dev::Score
                ("namespace Dev { MFO_HD inline float Score(float x) { return x; } }\nMFO_HD inline float F(float x) { return Host::Score(x); }",
                 "namespace Dev { MFO_HD inline float Score(float x) { return x; } }\nMFO_HD inline float F(float x) { return Dev::Score(x); }"),
                ("namespace A::Dev { MFO_HD inline float Score(float x) { return x; } }\nMFO_HD inline float F(float x) { return detail::Score(x); }",
                 "namespace A::Dev { MFO_HD inline float Score(float x) { return x; } }\nMFO_HD inline float F(float x) { return A::Dev::Score(x); }"),
                ("struct P { MFO_HD static P Off() { return P(); } };\nMFO_HD inline P F() { return Q::Off(); }",
                 "struct P { MFO_HD static P Off() { return P(); } };\nMFO_HD inline P F() { return P::Off(); }"),
                # the parenthesised name form is a call too: only std::max / clamp pass
                ("MFO_HD inline float F(float x) { return (Host::Clamp)(x); }",
                 "MFO_HD inline float F(float x) { return (std::max)(x, 1.0f) + std::max(x, 0.0f) + std::clamp(x, 0.0f, 1.0f); }"),
                # G4c2: `if constexpr (...)` is the keyword, not a call; a call inside its branch still is
                ("template <class T> MFO_HD inline float F(const T& t) { if constexpr (requires { t.n; }) return HostRead(t); return 0.0f; }",
                 "template <class T> MFO_HD inline float F(const T& t) { if constexpr (requires { t.n; }) return static_cast<float>(t.n); return 0.0f; }"),
                ("MFO_HD inline float F(float x) { return std::abs(x); }",
                 "MFO_HD inline float F(float x) { return x + std::numeric_limits<float>::max() + std::numeric_limits<float>::epsilon(); }"),
                # a lambda, a functor parameter, a functional cast and a direct-initialised declaration are not calls of a function
                ("MFO_HD inline float F(float x) { auto g = [&](float y) { return y * x; }; return h(x); }",
                 "MFO_HD inline float F(float x) { auto g = [&](float y) { return y * x; }; return g(x); }"),
                ("template <class G> MFO_HD inline float F(float x, G g) { return k(x); }",
                 "template <class G> MFO_HD inline float F(float x, G g) { return g(x); }"),
                ("template <class T> MFO_HD inline T Z() { return Make(0); }",
                 "template <class T> MFO_HD inline T Z() { return T(0); }"),
                ("struct Pod { float v; };\nMFO_HD inline float F(float x) { Pod p(x); return Host(p.v); }",
                 "struct Pod { float v; };\nMFO_HD inline float F(float x) { Pod p(x); return Pod(x).v + p.v; }")],
}
PLANTED["std-min"] = [
    ("MFO_HD inline float F(float x) { return (std::min)(x, 1.0f); }", "MFO_HD inline float Min(float a, float b) { return b < a ? b : a; } MFO_HD inline float F(float x) { return Min(x, 1.0f); }"),
    ("MFO_HD inline float F(float x) { return std::min<float>(x, 1.0f); }", "MFO_HD inline float F(float x) { return (std::max)(x, 1.0f); }")]
PLANTED["list-size"] = [
    ("template <Kernel::SnapContract S> MFO_HD inline int N(const S& a_s) { return static_cast<int>(a_s.foes.size()); }",
     "template <Kernel::SnapContract S> MFO_HD inline int N(const S& a_s) { int n = 0; for (const auto& f : a_s.foes) { (void)f; ++n; } return n; }"),
    ("template <class L>\n    requires Kernel::KList<L>\nMFO_HD inline bool E(const L& a_l) { return a_l.size() == 0; }",
     "template <class L>\n    requires Kernel::KList<L>\nMFO_HD inline bool E(const L& a_l) { for (const auto& x : a_l) { (void)x; return false; } return true; }"),
    ("template <Kernel::CombatantContract C> MFO_HD inline int R(const C* a_c) { return static_cast<int>(a_c->resists.size()); }",
     "struct KS { MFO_HD int size() const { return 0; } };\nMFO_HD inline int R(KS a_l) { return a_l.size(); }"),   # a KSpan of its own, not templated: allowed
]
TOP_LEVEL = {"mutable-global", "hd-call", "list-size"}


def selftest():
    bad = []
    wrap = lambda rule, s: s + "\n" if rule in TOP_LEVEL else "void planted_scope() {\n" + s + "\n}\n"
    for rule in RULE_NAMES:
        if not PLANTED.get(rule): bad.append("rule %s has no planted defect" % rule); continue
        for dirty, clean in PLANTED[rule]:
            got = {r for _, _, r, _ in lint_text("planted", wrap(rule, dirty), True)}
            if rule not in got: bad.append("rule %s did not fire on: %s" % (rule, dirty))
            got = {r for _, _, r, _ in lint_text("clean", wrap(rule, clean), True)}
            if got: bad.append("clean twin of %s fired %s on: %s" % (rule, sorted(got), clean))
            allowed = {r for _, _, r, _ in lint_text("allowed", wrap(rule, dirty + "  // klint-allow(%s): planted" % rule), True)}
            if rule in allowed: bad.append("klint-allow(%s) did not silence: %s" % (rule, dirty))
            noreason = {r for _, _, r, _ in lint_text("noreason", wrap(rule, dirty + "  // klint-allow(%s):" % rule), True)}
            if rule not in noreason: bad.append("klint-allow(%s) without a why silenced: %s" % (rule, dirty))
    # scope: an MFO_HD function outside the kernel dir is linted, its non-MFO_HD neighbour is not; comments and strings never fire; outside
    # the kernel dir a namespace-scope __device__ variable is flagged, a host global is not
    src = ("#define MFO_HD\nint Host() { std::vector<int> v; return 0; }\nMFO_HD inline int Dev(int x) {\n    std::vector<int> v;\n    return x;\n}\n"
           "MFO_HD inline int Ok(int x) { return x; }  // std::vector<int> in a comment\nMFO_HD inline const char* S() { return \"std::vector<int>\"; }\n"
           "int host_counter = 0;\n__device__ int dev_counter = 0;\n")
    got = [(ln, r) for _, ln, r, _ in lint_text("scope", src, False)]
    if got != [(4, "container"), (10, "mutable-global")]: bad.append("MFO_HD scope: expected [(4, 'container'), (10, 'mutable-global')], got %s" % got)
    if lint_text("deleted", "struct A { A(const A&) = delete; };\n", True): bad.append("'= delete' fired the heap rule")
    lit = "void f() {\n    const char c = u8'x'; std::vector<int> v;\n}\n"   # a character literal after u8 is still a literal, the line still linted
    if {r for _, _, r, _ in lint_text("u8", lit, True)} != {"container"}: bad.append("u8'x' literal handling broke the line")
    for b in bad: print("klint selftest FAIL: " + b)
    n = sum(len(v) for v in PLANTED.values())
    if not bad: print("klint selftest PASS: %d rules, %d planted defects, each fires, its clean twin is quiet, allow needs a why; MFO_HD scope ok" % (len(RULE_NAMES), n))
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
