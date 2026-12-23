#!/usr/bin/env python3
"""tools/gpu/b3/step_rec.py <copy of tools/iaus_sim>: puts StepRec.h's hooks into a PRIVATE copy of the sim (never into the repo's own). Every anchor must be there once."""
import re, sys
d = sys.argv[1]
def edit(name, subs):
    p = f'{d}/{name}'; s = open(p).read()
    for a, b in subs:
        if s.count(a) != 1: sys.exit(f'step_rec: {name}: {s.count(a)} of {a[:90]!r}')
        s = s.replace(a, b)
    open(p, 'w').write(s)
decl = '''    struct Fight; struct Body; struct Ctl;
    namespace StepRec { inline void Tick(const Fight&); inline void BodyStart(const Fight&, const Body&); inline void BodyEnd(const Fight&, const Body&, int); inline void Late(const Fight&, const Body&); inline void Drops(const Fight&, bool); inline void Drew(float); inline void Moved(const Fight&, const Body&, float, float, float, bool, const Body*); inline bool Held(bool); inline bool Order(bool); inline void Choose0(Fight&, Body&, bool); inline void Choose1(const Fight&, const Body&);
        inline void Tally0(const Fight&); inline void Tally1(const Fight&); inline void BurstOn(); inline void Burst0(const Fight&, const Body&); inline void Burst1(const Fight&); inline void Away(const Fight&, const Body&, float, float, const Body*, bool, const EQ::Vec3&, std::int32_t); inline void Hide(const Fight&, const Body&, const Ctl&, std::uint32_t, const Body*, bool, float, float);
        struct Open { Fight& F; Body& x; Open(Fight& f, Body& y, bool feet) : F(f), x(y) { Choose0(F, x, feet); } ~Open() { Choose1(F, x); } }; struct Turn { const Fight& F; const Body& x; ~Turn() { BodyEnd(F, x, 1); } }; }
'''
w = open(f'{d}/World.h').read()
if w.count('    struct Occluder { float x, y, r; };') != 1: sys.exit('step_rec: no Occluder')
edit('World.h', [
    ('    struct Occluder { float x, y, r; };', decl + '    struct Occluder { float x, y, r; };'),
    ('#include "iaus_sim/MoveWorld.h"  // S2: the movement pass in this world', '#include "iaus_sim/MoveWorld.h"\n#include "gpu/b3/Step.h"\n#include "gpu/b3/StepRec.h"'),
    ('bool split = false; std::uint64_t splitSeed', 'bool split = true; std::uint64_t splitSeed'),
    ('st += 0x9E3779B97F4A7C15ULL; return static_cast<float>(Mix64(st) >> 40) * (1.0f / 16777216.0f);', 'st += 0x9E3779B97F4A7C15ULL; const float rec_ = static_cast<float>(Mix64(st) >> 40) * (1.0f / 16777216.0f); StepRec::Drew(rec_); return rec_;'),
    ('            SetArena(); MFO_G0_STEP(*this)', '            StepRec::Tick(*this); SetArena(); MFO_G0_STEP(*this)'),
    ('                Body& x = b[i]; if (!x.alive) continue;\n                if (x.c.downed)', '                Body& x = b[i]; if (!x.alive) continue; StepRec::BodyStart(*this, x); const StepRec::Turn recTurn_{ *this, x };\n                if (x.c.downed)'),
    ('                if (g_v3.lof && x.ctl >= 0 && x.act == Act::Cast && x.actIaus && x.hitAt >= 0 && !x.castStarted && now >= x.claimUntil', '                StepRec::BodyEnd(*this, x, 0);\n                if (g_v3.lof && x.ctl >= 0 && x.act == Act::Cast && x.actIaus && x.hitAt >= 0 && !x.castStarted && now >= x.claimUntil'),
    ('{ Body& x = b[i]; if (!Up(x)) continue;\n                if (Busy(x)) {', '{ Body& x = b[i]; StepRec::Late(*this, x); if (!Up(x)) continue;\n                if (Busy(x)) {'),
    ('        void Brain(Body& x) {', '        void Brain(Body& x) { const StepRec::Open rec_(*this, x, false);'),
    ('        void Feet(Body& x) {', '        void Feet(Body& x) { const StepRec::Open rec_(*this, x, true);'),
    ('            if (c && move && MoveWalk(*this, x)) return;', '            if (c && move && StepRec::Order(MoveWalk(*this, x))) return;'),
    ('            if (move && MoveWalk(*this, x)) return;   // S2', '            if (move && StepRec::Order(MoveWalk(*this, x))) return;   // S2'),
    ('            if (env) { EnvMove(*this, x, tx, ty, speed, away, to, point); return; }', '            StepRec::Moved(*this, x, tx, ty, speed, away, to); if (env) { EnvMove(*this, x, tx, ty, speed, away, to, point); return; }'),
    ('            Body& pl = Player(); bool pressed = false; bool anyFoe', '            StepRec::Tally0(*this); Body& pl = Player(); bool pressed = false; bool anyFoe'),
    ('            if (over) t.dur = now;', '            if (over) t.dur = now; StepRec::Tally1(*this);'),
    ('            const Tuning& lt = *ActiveTuning();\n            const double gw', '            StepRec::BurstOn(); const Tuning& lt = *ActiveTuning();\n            const double gw'),
    ('                if (!x.alive) continue;\n                if (x.burstHp >= 0.0f) {', '                if (!x.alive) continue; StepRec::Burst0(*this, x);\n                if (x.burstHp >= 0.0f) {'),
    ('                MFO::Iaus::Estimate::BurstReads(x.burst, now, gw, mw, bw, x.burstGross, x.burstMax);\n            }', '                MFO::Iaus::Estimate::BurstReads(x.burst, now, gw, mw, bw, x.burstGross, x.burstMax);\n            } StepRec::Burst1(*this);'),
])
s = open(f'{d}/World.h').read()
def tail(s, head, new):   # the function's own `return have;`
    i = s.index(head); j = s.index('return have;', i); return s[:j] + new + s[j:]
s = tail(s, '[[nodiscard]] bool ConcealPick(', 'StepRec::Hide(*this, x, c, flee ? 1u : 0u, nullptr, have, gx, gy); ')
s = tail(s, '[[nodiscard]] bool StepPick(', 'StepRec::Hide(*this, x, c, bow ? 6u : 2u, tf, have, gx, gy); ')
open(f'{d}/World.h', 'w').write(s)
edit('EnvWorld.h', [
    ('!away && to && EnvApprBlocked(F, x, to->c.id)', '!away && to && StepRec::Held(EnvApprBlocked(F, x, to->c.id))'),
    ('        const EQ::View v = EnvViewOf(F);\n        for (Body& x : F.b) { if (!x.alive) continue; Nav& n = x.nav;', '        const EQ::View v = EnvViewOf(F); StepRec::Drops(F, false);\n        for (Body& x : F.b) { if (!x.alive) continue; Nav& n = x.nav;'),
    ('        if (F.sanityAt <= F.now) {', '        StepRec::Drops(F, true); if (F.sanityAt <= F.now) {'),
])
s = open(f'{d}/EnvWorld.h').read(); s = tail(s, 'inline bool EnvAwayPick(', 'StepRec::Away(F, x, fromX, fromY, keep, have, out, outTri); '); open(f'{d}/EnvWorld.h', 'w').write(s)
