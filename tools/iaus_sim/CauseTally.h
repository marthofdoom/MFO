#pragma once
// iaus_sim/CauseTally.h -- the sim's glue of the S2a cause counters (sim-plan-1130): it reads a Fight and feeds the pure ContactCause.h, and it sorts
// the blows the subject BEGINS by whether a power attack was available. OBSERVERS ONLY: no random number is drawn, nobody is moved, and nothing
// written here (Fight::cobs, the Tally fields of S2a) is read by any decision, by Utility or by J. Included at the end of World.h.
//
// POWER AVAILABILITY (marth 11-30, Q5 "share when PA was available"): a blow is begun with a power attack AVAILABLE when his body is free, his
// stamina pays PowerStamina, and some road could begin one now: the engine's own draw (World.h Brain: engPower, not denied by a ch.18 cap that
// MixGate would apply) or the IAUS power row (offered at his last decision and off its hard cooldown). powTaken% = power blows of the available
// ones. The rest are sorted held / stamina / cooldown (the row was offered but cooling and the engine road is shut) / ineligible.
namespace Sim {

    namespace CauseDetail {
        namespace C = MFO::Iaus::Contact;
        [[nodiscard]] inline bool BodyHeld(const Fight& F, const Body& x) {   // Oracle.h OracleHeld's body terms (a movement order is a choice, not a hold)
            return x.hitAt >= 0 || F.now < x.staggerUntil || F.now < x.ctrlUntil || (x.actIaus && F.now < x.actEnd);
        }
        [[nodiscard]] inline C::Observer::Seen& SeenOf(C::Observer& o, std::uint32_t id) {
            for (auto& s : o.foes) if (s.id == id) return s;
            o.foes.push_back({ id, -1.0, -1.0 }); return o.foes.back();
        }
    }

    inline void CauseTick(Fight& F, const Ctl& c, const Body& x, bool contact) {
        namespace C = MFO::Iaus::Contact;
        const C::ContactTuning& T = C::g_contactT;
        C::Observer& o = F.cobs;
        // the history: his position, the foes' first-up and first-on-him times, his last melee blow
        o.ring[static_cast<std::size_t>(o.head)] = { x.c.x, x.c.y, x.c.z, F.now }; o.head = (o.head + 1) % C::Observer::kRing; o.n = std::min(o.n + 1, C::Observer::kRing);
        for (const Body& f : F.b) if (f.role == Role::Foe && Fight::Up(f)) { auto& s = CauseDetail::SeenOf(o, f.c.id); if (s.firstUp < 0.0) s.firstUp = F.now; if (s.firstOnMe < 0.0 && f.c.targetId == x.c.id) s.firstOnMe = F.now; }
        if ((x.act == Act::Swing || x.act == Act::Power || x.act == Act::Bash) && F.now < x.actEnd) { o.swingAt = F.now; o.swingTarget = x.actTarget; }
        const bool gap = o.lastTick >= 0.0 && F.now - o.lastTick > 1.5 * TM::dt;   // he was down between two ticks: a new episode
        o.lastTick = F.now;
        if (!contact) { o.ep.live = false; return; }
        if (gap) o.ep.live = false;
        // the contact foes on him, and the facts read every tick
        bool outrun = false; const Body* nearest = nullptr; float nd = 1e30f;
        for (const Body& f : F.b) {
            if (f.role != Role::Foe || !Fight::Up(f)) continue;
            const float d = Fight::Dist(x, f); if (d >= T.contactR) continue;
            if (d < nd) { nd = d; nearest = &f; }
            if (f.c.targetId == x.c.id && C::Outruns(f.spec->run, x.spec->run, c.gate.disengage, g_residue.kiteSpeed)) outrun = true;
        }
        C::TickFacts tf; tf.held = CauseDetail::BodyHeld(F, x); tf.outrun = outrun;
        // the escape flood: at the episode's start, then at most every evalSec, reused while nothing it reads changed
        auto escape = [&]() -> const C::EscapeOut& {
            if (!F.env || x.nav.tri < 0) { o.esc = C::EscapeOut{}; o.esc.any = o.esc.inLeash = true; o.escAt = F.now; return o.esc; }
            const EQ::View v = EnvViewOf(F);
            std::uint64_t key = SimEnv::Mix(v.stamp ^ (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x.nav.tri)) << 1));
            std::vector<C::FoeAt> foes; foes.reserve(16);
            for (const Body& f : F.b) if (f.role == Role::Foe && Fight::Up(f)) { foes.push_back({ { f.c.x, f.c.y, f.c.z }, f.c.targetId == x.c.id });
                key = SimEnv::Mix(key ^ (static_cast<std::uint64_t>(static_cast<std::uint32_t>(f.nav.tri)) * 2u + (f.c.targetId == x.c.id ? 1u : 0u))); }
            const bool leash = c.leash > 0.0f; key = SimEnv::Mix(key ^ (leash ? 0x5EA5ULL : 0ULL));
            if (o.escAt >= 0.0 && key == o.escKey) { o.escAt = F.now; return o.esc; }
            C::EscapeIn in; in.v = &v; in.me = { x.c.x, x.c.y, x.c.z }; in.tri = x.nav.tri; in.who = WalkerOf(x); in.foes = foes;
            in.leash = leash; in.player = { F.b[0].c.x, F.b[0].c.y, F.b[0].c.z }; in.leashR = c.leash;
            o.esc = C::FindEscape(in, T); o.escKey = key; o.escAt = F.now; return o.esc;
        };
        C::Why why;
        if (!o.ep.live) {
            C::StartFacts sf;
            if (nearest) {   // closed: his own displacement toward the nearest contact foe over the lookback, or a melee blow at a contact foe in it
                const int back = std::clamp(static_cast<int>(std::lround(T.lookback / TM::dt)), 1, o.n - 1 > 0 ? o.n - 1 : 1);
                const C::Observer::Pos& p0 = o.ring[static_cast<std::size_t>((o.head - 1 - back + 2 * C::Observer::kRing) % C::Observer::kRing)];
                if (o.n > 1 && p0.t >= 0.0) {
                    const float dx = nearest->c.x - x.c.x, dy = nearest->c.y - x.c.y, l = std::max(1.0f, std::hypot(dx, dy));
                    const float toward = ((x.c.x - p0.x) * dx + (x.c.y - p0.y) * dy) / l;
                    sf.closed = toward >= T.closeMinU;
                }
                if (o.swingAt >= 0.0 && F.now - o.swingAt <= T.lookback) for (const Body& f : F.b) if (f.c.id == o.swingTarget && f.role == Role::Foe && Fight::Up(f) && Fight::Dist(x, f) < T.contactR) sf.closed = true;
            }
            sf.ruling = (c.goIn != kGoNone || (c.partyPct > 0 && c.fam == Cls::Ranged)) && F.GoInOk(c, x);
            sf.held = tf.held; sf.outrun = outrun;
            for (const Body& f : F.b) if (f.role == Role::Foe && Fight::Up(f) && Fight::Dist(x, f) < T.contactR) { const auto& s = CauseDetail::SeenOf(o, f.c.id);
                if ((s.firstOnMe >= 0.0 && F.now - s.firstOnMe < T.react) || (s.firstUp > 0.0 && F.now - s.firstUp < T.react)) sf.ambush = true; }
            const C::EscapeOut& e = escape();
            why = C::Classify(sf, e);
            o.ep = C::Episode{}; o.ep.live = true; o.ep.why = why; o.ep.start = F.now;
            o.ep.grace = C::GraceOf(x.spec->run, T);
            ++F.t.contactEpisodes;
        } else {
            const C::Cause k = C::CauseOf(o.ep.why);
            const bool ask = (k == C::Cause::Confined || o.ep.why == C::Why::Stayed) && F.now - o.escAt >= T.evalSec;
            const C::EscapeOut* e = ask ? &escape() : nullptr;
            why = C::Advance(o.ep, F.now, tf, e, T);
        }
        F.t.contactWhySec[static_cast<std::size_t>(why)] += TM::dt;
    }

    inline void CauseBlow(Fight& F, const Body& x, Act kind, float dur) {
        if (x.ctl != 0 || F.ctl.empty()) return;
        const Ctl& c = F.ctl[0]; const Weapon& w = x.spec->melee;
        const bool held = CauseDetail::BodyHeld(F, x);
        const bool stamina = x.c.sp < PowerStamina(F.D->rules, w);
        // the engine road (World.h Brain, MixGate): open unless the class has none or its ch.18 cap would deny a drawn power attack now
        const bool mix = g_t2.c8; bool engine = mix || c.gate.powerAttack || !c.gate.resolved;
        if (engine && mix && c.shareMax >= 0.0f && (c.atkN >= 8 || g_mixPartial)) { int p = 0; for (int i = 0; i < c.atkN; ++i) p += c.atkWin[i];
            if (c.atkN && static_cast<float>(p) / static_cast<float>(c.atkN) > c.shareMax) engine = false; }
        const int k = static_cast<int>(MFO::Iaus::Contact::BlowClass(kind == Act::Power, held, stamina, engine, F.cobs.powRow));
        F.t.powBlowSec[k] += dur; ++F.t.powBlowN[k];
        if (F.cobs.powRow == 2) F.t.powRowReadySec += dur;
        if (kind == Act::Power && k != 0) ++F.t.powAcctBad;   // the accounting self-check (S2a acceptance 3): a power attack begun is always one that was available
    }

    // At each of the subject's IAUS decisions (Policy.h IausPolicy::Serve, after FillCooldowns): the state of his power row.
    inline void CauseNoteRow(Fight& F, int ci, std::span<const Candidate> actions) {
        if (ci != 0) return;
        std::uint8_t st = 0;
        for (const Candidate& k : actions) if (k.family == Family::PowerAttack) st = std::max<std::uint8_t>(st, k.f.hardCooldownLeft > 0.0f ? 1 : 2);
        F.cobs.powRow = st;
    }
}
