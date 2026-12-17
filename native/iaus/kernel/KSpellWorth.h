#pragma once
// native/iaus/kernel/KSpellWorth.h -- WHAT ONE CAST OF A SPELL IS WORTH, in the KERNEL SUBSET (GPU slice G4c1, Docs/research/2026-12/gpu-sim-plan.md
// 4 and 8; marth 2026-12-16, option A: one text, templated over the snapshot type).
// MOVED, NOT REWRITTEN: the table SpellWorth (plain floats, from iaus/SpellWorthTable.h), SpellIn and Worth (from iaus/SpellWorth.h, whose header
// still documents the unit, every input and every term), and every term's body (from iaus/SpellWorth.cpp). Namespaces and names are kept, so every
// caller (Generate.cpp, the harness, the sim) is unchanged; iaus/SpellWorth.h includes this file, iaus/SpellWorth.cpp keeps the knob table
// (string_view names: host only). The only changes of form: the .cpp's out-of-line definitions are inline here (and keep the header's
// [[nodiscard]]); each reader of a Snapshot / SpellEntry / Combatant is a template over that type (kernel/KSnap.h's contract); the .cpp's
// anonymous-namespace helpers live in Estimate::SpellWorthTerms, called qualified (MFO-B1007, G4c2: no using-directive); DotOverLife is defined before
// OffenseOnTarget, its caller (a template needs its non-dependent callees declared first; the .cpp had the header's declarations for that);
// std::isfinite -> K::IsFinite (G3), std::clamp -> Prune::ClampStd (G4a; lo <= hi at every call here, all constants); a loop's or a lambda's
// `const Combatant&` / `const SpellEntry&` -> `const auto&`.
// TO ADD a term: a field in SpellWorth (and its knob row in SpellWorth.cpp) and a read in SpellWorthOn (principle 12, as before).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KEstimate.h"   // Pos, Dps, SpellOn, StrikeDistance, MustClose, Apart, IncomingOn, kAvPoisonResist, kAvResistMagic
#include "iaus/kernel/KPrune.h"      // Prune::Nature, Prune::ClampStd
#include "iaus/kernel/KSnap.h"

#include <algorithm>   // std::max / std::min: constexpr, so host and device

namespace MFO::Iaus {

    // THE NAMED TABLE. One struct, one name per field (`sw.<field>` in shared.txt, the tuner and the sim). PLACEHOLDERS, not searched yet.
    struct SpellWorth {
        // ── how far the reader is LIVE ───────────────────────────────────────────────────────────────────────────────────────────────
        // 0 (SHIPPED) = every Facts::expDamage / expRate / bestDamage / effectRate / healRate / bestHealRate / controlSec / expHeal stays today's estimate, bit for bit, and the
        // reader is never called. 1 = the reader's answer where it KNOWS the cast; between = the blend. A cast the reader does not know keeps today's estimate
        // at any value (never a 0 that reads as "worthless"). Values become live through the tuning round, not here.
        float live = 0.0f;
        // ── seconds a cast costs ─────────────────────────────────────────────────────────────────────────────────────────────────────
        // claim to fire: from the decision to the moment the engine's caster starts the spell. Base, then what each cast family adds (the field's
        // claim-to-fire tables differ by family: iaus-sim-v3.md 13.2; a per-ROW split needs the engine row on SpellEntry, which nothing reads yet).
        float landSecBase = 0.9f;
        float landSecOffense = 0.0f;
        float landSecControl = 0.0f;
        float landSecHeal = 0.0f;
        float landSecBuff = 0.0f;
        float landSecSummon = 0.0f;
        float landSecWard = 0.0f;
        float recoverSec = 0.5f;            // after the release, before his next action
        // a concentration spell: the share of Tuning::concChannelSec a stream really holds (line-of-fire holds, the foe walking out), and the
        // shortest channel that counts at all
        float channelUptime = 0.7f;
        float channelMinSec = 0.5f;
        // ── area ─────────────────────────────────────────────────────────────────────────────────────────────────────────────────────
        float areaFoesIntoDamage = 1.0f;    // how far Facts::foesInArea multiplies the effect: 0 = one foe's worth (today), 1 = every foe in the area counts in full
        float areaFriendPenalty = 1.0f;     // a party member in the area: his share of the damage, times this, comes OFF the effect
        // ── damage over time ─────────────────────────────────────────────────────────────────────────────────────────────────────────
        float dotLifeShare = 1.0f;          // a DoT counts for min(its duration, the foe's expected life x this)
        float foeLifeFloorSec = 2.0f;       // a foe's expected life is never read shorter than this (one more exchange)
        // what +1 armor rating is worth as a share of the physical damage it stops (the engine's fArmorScalingFactor 0.12, percent per point), and the
        // share the engine never lets armor exceed (fMaxArmorRating 80 percent); a resist is read the same way against 85 points (the engine's cap)
        float armorPctPerPoint = 0.12f;
        float armorMitigationCap = 0.8f;
        // ── the other families, in the same unit ─────────────────────────────────────────────────────────────────────────────────────
        float controlDpsScale = 1.0f;       // control: held seconds x the foe's damage rate x this
        float buffDpsScale = 1.0f;          // buff: damage prevented or added per second it is up x this
        float wardDpsScale = 1.0f;          // ward: incoming magic damage per second absorbed x this
        float summonDpsScale = 1.0f;        // summon: (its damage rate + the damage it draws) x this
        float summonLifeSec = 20.0f;        // how long a summoned body is expected to stand in a fight (capped by the spell's own duration)
        float redundantEffectScale = 0.0f;  // a spell whose effect archetype is already live on the target (another spell's fire DoT, a weaker armor spell): its effect x this
        float killConfirmBonus = 0.0f;      // added share for the cheapest spell that finishes a foe before it acts again
        // ── magicka per fight ────────────────────────────────────────────────────────────────────────────────────────────────────────
        float magickaHorizonSec = 30.0f;    // the fight length the pool is weighed against when Snapshot::fightSec is unknown
        float magickaDryPenalty = 0.5f;     // the share of a cast's effect that is charged when paying for it would leave him dry before the horizon
        // ── a start that never fires (never a veto: marth "run every spell") ─────────────────────────────────────────────────────────
        float failedStartSec = 4.0f;        // the seconds a claim holds his hand before the never-started release, charged by the row's failure share
    };


    namespace Estimate {

        // What the reader needs beside the SpellEntry and the Snapshot. A field < 0 = NOT KNOWN: its term does not apply (item 3 of the header).
        struct SpellIn {
            float chargeSec = -1.0f;        // the spell's own charge time (fire-and-forget)
            float dotPerSec = -1.0f;        // damage over time, per second
            float dotSec = -1.0f;           // ... for this long
            float directDamage = -1.0f;     // the direct part of SpellEntry::damage (with dotPerSec known: damage = direct + dotPerSec x dotSec)
            float failShare = -1.0f;        // the share of his claims on this spell's row that never start (0..1)
            float foesInArea = -1.0f;       // Facts::foesInArea at this target
            float friendsInArea = -1.0f;    // party members inside the area at this target
            float foeLifeSec = -1.0f;       // the target's expected remaining life
            float fightSec = -1.0f;         // the fight's expected remaining length
            float summonDps = -1.0f;        // the summoned body's damage rate
            float buffPerSec = -1.0f;       // a buff: damage prevented or added per second while it is up
            float buffSec = -1.0f;          // ... for this long
            float wardPerSec = -1.0f;       // a ward: incoming magic damage per second it would absorb
            float wardPower = -1.0f;        // ... and the power it breaks at (< 0 = not known: no cap)
            bool  redundant = false;        // its effect archetype is already live on the target from another spell
            float magickaRegenPerSec = -1.0f;   // < 0 = not known (counted 0 by MagickaShare)
        };

        struct Worth {
            bool  known = false;            // false: the reader could not value this cast (the caller keeps today's estimate; never a 0 that reads as "worthless")
            float effect = 0.0f;            // the unit above, per cast
            // What the cast does to THIS ONE target, the number Cons::Overkill / HealFit compare with his health (Facts::expDamage / expHeal): offense = the foe's
            // resists and the DoT over his life, no area, no bonus, no magicka share; a heal = its whole heal, NOT capped at what is missing. A stream is let go
            // when the foe drops / the recipient is full, so it passes the health by at most one second of itself. 0 for the other natures.
            float onTarget = 0.0f;
            float seconds = 0.0f;           // claim to fire + charge or channel + recover
            float magicka = 0.0f;           // what the cast costs him
            [[nodiscard]] MFO_HD float PerSecond() const { return known && seconds > 0.0f ? effect / seconds : 0.0f; }
            [[nodiscard]] MFO_HD float PerMagicka() const { return known && magicka > 0.0f ? effect / magicka : 0.0f; }
        };

        namespace SpellWorthTerms {
            inline constexpr float kResistCapPoints = 85.0f;   // the engine's cap on a resist (fMaxResistance's default 85)

            [[nodiscard]] MFO_HD inline float Fin(float a_v, float a_or) { return K::IsFinite(a_v) ? a_v : a_or; }

            // The foes whose damage is coming in on a_who NOW: they target him and can reach him (IncomingOn's own filter). a_magic = a spell in the hand, else a weapon.
            template <Kernel::SnapContract S, Kernel::CombatantContract C, class Fn>
            MFO_HD inline void ForIncoming(const S& a_s, const C& a_who, bool a_magic, Fn a_fn) {
                const float strike = StrikeDistance(a_s);
                for (const auto& f : a_s.foes) {
                    if (f.targetId == 0 || f.targetId != a_who.id || f.paralysed || f.fleeing) continue;
                    if (MustClose(f) && Apart(f, a_who) > strike) continue;
                    if (f.hitIsMagic == a_magic) a_fn(f);
                }
            }
            template <Kernel::SnapContract S, Kernel::CombatantContract C>
            [[nodiscard]] MFO_HD inline float IncomingKind(const S& a_s, const C& a_who, bool a_magic) {
                float sum = 0.0f;
                ForIncoming(a_s, a_who, a_magic, [&](const auto& f) { sum += Dps(f, a_who); });
                return sum;
            }

            // The magic damage per second a resist buff stops. Dps carries NO resist for a magic hit, so each foe's is taken through the engine's two terms
            // (SpellOn's rule: the primary resist, kPoisonResist for a poison hit and else kResistMagic, then the element) before and after the buff.
            template <Kernel::SnapContract S, Kernel::SpellEntryContract E, Kernel::CombatantContract C>
            [[nodiscard]] MFO_HD inline float ResistPrevented(const S& a_s, const C& a_who, const E& a_e) {
                const auto added = [&](int av) { float m = 0.0f; for (const auto& r : a_e.buffResists) if (r.first == av) m = (std::max)(m, Pos(r.second)); return m; };
                const auto keep = [](float points) { return 1.0f - (std::min)(kResistCapPoints, Fin(points, 0.0f)) / 100.0f; };
                float per = 0.0f;
                ForIncoming(a_s, a_who, true, [&](const auto& f) {
                    const int   prim = f.incomingAv == kAvPoisonResist ? kAvPoisonResist : kAvResistMagic;
                    const float p = prim == kAvResistMagic ? a_who.magicResist : a_who.Resist(prim);
                    const bool  el = f.incomingAv >= 0 && f.incomingAv != prim;
                    const float e = el ? a_who.Resist(f.incomingAv) : 0.0f;
                    const float before = keep(p) * keep(e), after = keep(Fin(p, 0.0f) + added(prim)) * keep(Fin(e, 0.0f) + (el ? added(f.incomingAv) : 0.0f));
                    per += Dps(f, a_who) * (std::max)(0.0f, before - after);
                });
                return per;
            }

            template <Kernel::SpellEntryContract E>
            [[nodiscard]] MFO_HD inline bool Concentrates(const E& a_e) { return a_e.concentration; }
        }

        // The family's claim-to-fire seconds (the table's landSec<Family>).
        namespace SpellWorthTerms {
            template <Kernel::SpellEntryContract E>
            [[nodiscard]] MFO_HD inline float LandSec(const E& a_e, const SpellWorth& a_t) {
                float fam = 0.0f;
                switch (a_e.nature) {
                case Prune::Nature::Offense: fam = a_t.landSecOffense; break;
                case Prune::Nature::Control: fam = a_t.landSecControl; break;
                case Prune::Nature::Heal:    fam = a_t.landSecHeal; break;
                case Prune::Nature::Buff:    fam = a_t.landSecBuff; break;
                case Prune::Nature::Summon:  fam = a_t.landSecSummon; break;
                case Prune::Nature::Ward:    fam = a_t.landSecWard; break;
                default: break;
                }
                return a_t.landSecBase + fam;
            }
        }

        [[nodiscard]] MFO_HD inline float ChannelSeconds(const SpellWorth& a_t, float a_concChannelSec) {
            if (!K::IsFinite(a_concChannelSec)) return -1.0f;
            return (std::max)(a_t.channelMinSec, a_concChannelSec * a_t.channelUptime);
        }

        template <Kernel::SpellEntryContract E, Kernel::CombatantContract C>
        [[nodiscard]] MFO_HD inline float HeldSeconds(const E& a_e, const C& a_target, const SpellWorth& a_t, const SpellIn& a_in, float a_concChannelSec) {
            float sec = ChannelSeconds(a_t, a_concChannelSec);
            if (sec < 0.0f) return sec;
            if ((a_e.nature == Prune::Nature::Offense || a_e.nature == Prune::Nature::Control) && a_in.foeLifeSec >= 0.0f)
                sec = (std::min)(sec, (std::max)(a_t.foeLifeFloorSec, a_in.foeLifeSec));   // the foe is dead: the stream is let go
            if (a_e.nature == Prune::Nature::Heal && Pos(a_e.heal) > 0.0f && Pos(a_target.hpMax) > 0.0f)
                sec = (std::min)(sec, (std::max)(a_t.channelMinSec, (std::max)(0.0f, a_target.hpMax - SpellWorthTerms::Fin(a_target.hp, 0.0f)) / a_e.heal));   // he is full
            return sec;
        }

        [[nodiscard]] MFO_HD inline float DotOverLife(const SpellWorth& a_t, float a_dotPerSec, float a_dotSec, float a_foeLifeSec) {
            if (!(a_dotPerSec >= 0.0f) || !(a_dotSec >= 0.0f)) return -1.0f;
            if (!(a_foeLifeSec >= 0.0f)) return a_dotPerSec * a_dotSec;   // the foe's life is not known: the whole duration
            const float life = (std::max)(a_t.foeLifeFloorSec, a_foeLifeSec * a_t.dotLifeShare);
            return a_dotPerSec * (std::min)(a_dotSec, life);
        }

        template <Kernel::SpellEntryContract E, Kernel::CombatantContract C>
        [[nodiscard]] MFO_HD inline float OffenseOnTarget(const E& a_e, const C& a_foe, const SpellWorth& a_t, const SpellIn& a_in, float a_heldSec) {
            if (!a_e.measured || !(Pos(a_e.damage) > 0.0f)) return -1.0f;
            const float resisted = SpellOn(a_e, a_foe) / Pos(a_e.damage);   // the foe's resists, the one rule (Estimate::SpellOn), as a share
            if (SpellWorthTerms::Concentrates(a_e)) return Pos(a_e.damage) * (std::max)(0.0f, a_heldSec) * resisted;
            if (a_in.dotPerSec >= 0.0f && a_in.dotSec >= 0.0f) {   // the DoT part apart from the direct part
                const float direct = a_in.directDamage >= 0.0f ? a_in.directDamage : (std::max)(0.0f, Pos(a_e.damage) - a_in.dotPerSec * a_in.dotSec);
                return (direct + DotOverLife(a_t, a_in.dotPerSec, a_in.dotSec, a_in.foeLifeSec)) * resisted;
            }
            return Pos(a_e.damage) * resisted;
        }

        template <Kernel::SpellEntryContract E>
        [[nodiscard]] MFO_HD inline float CastSeconds(const E& a_e, const SpellWorth& a_t, const SpellIn& a_in, float a_heldSec) {
            float body = 0.0f;
            if (SpellWorthTerms::Concentrates(a_e)) {
                body = a_heldSec;
                if (!(body >= 0.0f)) return -1.0f;
            } else {
                if (!(a_in.chargeSec >= 0.0f)) return -1.0f;   // the charge time was not read: NOT KNOWN
                body = a_in.chargeSec;
            }
            const float fail = a_in.failShare >= 0.0f ? Prune::ClampStd(a_in.failShare, 0.0f, 1.0f) * a_t.failedStartSec : 0.0f;
            return (std::max)(0.0f, SpellWorthTerms::LandSec(a_e, a_t) + body + a_t.recoverSec + fail);
        }

        [[nodiscard]] MFO_HD inline float AreaFactor(const SpellWorth& a_t, float a_foesInArea, float a_friendsInArea) {
            if (!(a_foesInArea >= 0.0f)) return 1.0f;   // no area read: one foe
            const float foes = (std::max)(1.0f, a_foesInArea);
            const float friends = a_friendsInArea > 0.0f ? a_friendsInArea : 0.0f;
            return (std::max)(0.0f, 1.0f + a_t.areaFoesIntoDamage * (foes - 1.0f) - a_t.areaFriendPenalty * friends);
        }

        [[nodiscard]] MFO_HD inline float ControlHeldSec(const SpellWorth& a_t, float a_controlSec, float a_foeLifeSec) {
            if (!(a_controlSec >= 0.0f)) return -1.0f;
            return a_foeLifeSec >= 0.0f ? (std::min)(a_controlSec, (std::max)(a_t.foeLifeFloorSec, a_foeLifeSec)) : a_controlSec;
        }

        template <Kernel::CombatantContract C>
        [[nodiscard]] MFO_HD inline float ControlEffect(const SpellWorth& a_t, float a_controlSec, const C& a_foe) {
            const float hit = Pos(a_foe.hit), rate = Pos(a_foe.hitsPerSec);
            if (!(a_controlSec >= 0.0f) || !(hit > 0.0f) || !(rate > 0.0f)) return -1.0f;   // a foe whose damage was not measured: NOT KNOWN
            return a_controlSec * hit * rate * a_t.controlDpsScale;
        }

        [[nodiscard]] MFO_HD inline float BuffEffect(const SpellWorth& a_t, const SpellIn& a_in) {
            if (!(a_in.buffPerSec >= 0.0f) || !(a_in.buffSec >= 0.0f)) return -1.0f;
            const float sec = a_in.fightSec >= 0.0f ? (std::min)(a_in.buffSec, a_in.fightSec) : a_in.buffSec;
            return a_in.buffPerSec * sec * a_t.buffDpsScale;
        }

        [[nodiscard]] MFO_HD inline float WardEffect(const SpellWorth& a_t, const SpellIn& a_in, float a_wardSec) {
            if (!(a_in.wardPerSec >= 0.0f) || !(a_wardSec >= 0.0f)) return -1.0f;
            const float taken = a_in.wardPerSec * a_wardSec;
            return (a_in.wardPower >= 0.0f ? (std::min)(taken, a_in.wardPower) : taken) * a_t.wardDpsScale;   // a ward breaks at its power
        }

        [[nodiscard]] MFO_HD inline float SummonEffect(const SpellWorth& a_t, const SpellIn& a_in, float a_summonSec) {
            if (!(a_in.summonDps >= 0.0f) || !(a_summonSec >= 0.0f)) return -1.0f;
            return a_in.summonDps * (std::min)(a_summonSec, a_t.summonLifeSec) * a_t.summonDpsScale;
        }

        [[nodiscard]] MFO_HD inline float MagickaShare(const SpellWorth& a_t, float a_cost, float a_castSec, float a_magicka, float a_magickaRegenPerSec, float a_fightSec) {
            if (!(a_cost > 0.0f)) return 1.0f;   // a scroll, a staff, a free spell
            const float horizon = a_fightSec > 0.0f ? a_fightSec : a_t.magickaHorizonSec;
            const float regen = a_magickaRegenPerSec > 0.0f ? a_magickaRegenPerSec : 0.0f;
            const float casts = a_castSec > 0.0f ? (std::max)(1.0f, horizon / a_castSec) : 1.0f;
            const float have = (std::max)(0.0f, SpellWorthTerms::Fin(a_magicka, 0.0f)) + regen * horizon;
            return have >= a_cost * casts ? 1.0f : Prune::ClampStd(1.0f - a_t.magickaDryPenalty, 0.0f, 1.0f);
        }

        template <Kernel::SnapContract S, Kernel::CombatantContract C>
        [[nodiscard]] MFO_HD inline float FoeLifeSec(const S& a_s, const C& a_foe) {
            float dps = Dps(a_s.self, a_foe);
            for (const auto& a : a_s.allies) dps += Dps(a, a_foe);
            if (!(dps > 0.0f) || !(Pos(a_foe.hp) > 0.0f)) return -1.0f;
            return Pos(a_foe.hp) / dps;
        }

        template <Kernel::SnapContract S>
        [[nodiscard]] MFO_HD inline float FightSec(const S& a_s) {
            float sum = 0.0f;
            for (const auto& f : a_s.foes) {
                if (!(Pos(f.hp) > 0.0f)) continue;
                const float life = FoeLifeSec(a_s, f);
                if (life < 0.0f) return -1.0f;   // one foe's life unknown: the fight's length is not known
                sum += life;
            }
            return sum > 0.0f ? sum : -1.0f;
        }

        template <Kernel::SnapContract S, Kernel::SpellEntryContract E, Kernel::CombatantContract C>
        [[nodiscard]] MFO_HD inline SpellIn MakeSpellIn(const E& a_e, const C& a_target, const S& a_s, const SpellWorth& a_t,
                            float a_foesInArea, float a_friendsInArea) {
            SpellIn in;
            in.chargeSec = a_e.chargeSec;
            if (!SpellWorthTerms::Concentrates(a_e)) {   // a stream's measured damage is per second already (Fills.cpp counts it for 1 s): no DoT split
                in.dotPerSec = a_e.dotPerSec;
                in.dotSec = a_e.dotSec;
                in.directDamage = a_e.directDamage;
            }
            in.foesInArea = a_foesInArea;
            in.friendsInArea = a_friendsInArea;
            in.fightSec = FightSec(a_s);
            in.buffSec = a_e.buffSec;
            const bool foeSide = a_e.nature == Prune::Nature::Offense || a_e.nature == Prune::Nature::Control;
            if (foeSide) in.foeLifeSec = FoeLifeSec(a_s, a_target);
            if (a_e.nature == Prune::Nature::Buff && (a_e.buffArmor >= 0.0f || !a_e.buffResists.empty())) {
                float per = 0.0f;
                if (a_e.buffArmor >= 0.0f) {   // armor: the share of the physical damage coming in that the added rating stops, within the engine's cap
                    const float cur = Prune::ClampStd(SpellWorthTerms::Fin(a_target.armor, 0.0f), 0.0f, 1.0f);
                    const float add = (std::min)((std::max)(0.0f, a_t.armorMitigationCap - cur), a_e.buffArmor * a_t.armorPctPerPoint / 100.0f);
                    per += SpellWorthTerms::IncomingKind(a_s, a_target, false) * add / (std::max)(0.05f, 1.0f - cur);
                }
                if (!a_e.buffResists.empty()) per += SpellWorthTerms::ResistPrevented(a_s, a_target, a_e);
                in.buffPerSec = per;
            }
            if (a_e.nature == Prune::Nature::Ward && a_e.wardPower >= 0.0f) {
                in.wardPerSec = SpellWorthTerms::IncomingKind(a_s, a_target, true);
                in.wardPower = a_e.wardPower;
            }
            if (a_e.nature == Prune::Nature::Summon && a_e.summonHit >= 0.0f && a_e.summonHitsPerSec >= 0.0f && a_e.summonHp >= 0.0f && a_e.buffSec > 0.0f) {
                const float life = (std::min)(a_e.buffSec, a_t.summonLifeSec);
                const float draw = life > 0.0f ? (std::min)(a_e.summonHp / life, IncomingOn(a_s, a_target)) : 0.0f;   // the damage it takes off him
                in.summonDps = a_e.summonHit * a_e.summonHitsPerSec + draw;
            }
            return in;
        }

        template <Kernel::SnapContract S, Kernel::SpellEntryContract E, Kernel::CombatantContract C>
        [[nodiscard]] MFO_HD inline Worth SpellWorthOn(const E& a_e, const C& a_target, const S& a_s, const SpellWorth& a_t, const SpellIn& a_in,
                           float a_concChannelSec) {
            Worth w;
            const bool conc = SpellWorthTerms::Concentrates(a_e);
            const float held = conc ? HeldSeconds(a_e, a_target, a_t, a_in, a_concChannelSec) : 1.0f;   // a stream's measured effect is per second: x the seconds it is held
            const float secs = CastSeconds(a_e, a_t, a_in, held);
            if (!(secs >= 0.0f)) return w;
            float effect = -1.0f;
            switch (a_e.nature) {
            case Prune::Nature::Offense: {
                const float one = OffenseOnTarget(a_e, a_target, a_t, a_in, held);   // ONE foe: no area, no bonus, no magicka
                if (!(one >= 0.0f)) return w;
                // a stream is let go when the foe drops: it overkills by at most its own second
                w.onTarget = conc ? (std::min)(one, (std::max)(Pos(a_target.hp), SpellOn(a_e, a_target))) : one;
                effect = one * AreaFactor(a_t, a_in.foesInArea, a_in.friendsInArea);
                if (a_in.redundant) effect *= a_t.redundantEffectScale;
                if (a_t.killConfirmBonus > 0.0f && Pos(a_target.hp) > 0.0f && one >= a_target.hp) {   // the cheapest known spell that finishes the foe gets the bonus
                    bool cheaper = false;
                    for (const auto& o : a_s.book.entries) {
                        if (&o == &a_e || o.form == a_e.form || o.nature != Prune::Nature::Offense || !o.measured || !(o.cost < a_e.cost)) continue;
                        SpellIn oin;   // the same one-foe figure, from the entry's own parts
                        oin.foeLifeSec = a_in.foeLifeSec;
                        if (!SpellWorthTerms::Concentrates(o)) { oin.dotPerSec = o.dotPerSec; oin.dotSec = o.dotSec; oin.directDamage = o.directDamage; }
                        if (OffenseOnTarget(o, a_target, a_t, oin, SpellWorthTerms::Concentrates(o) ? HeldSeconds(o, a_target, a_t, oin, a_concChannelSec) : 1.0f) >= a_target.hp) { cheaper = true; break; }
                    }
                    if (!cheaper) effect *= 1.0f + a_t.killConfirmBonus;
                }
                break;
            }
            case Prune::Nature::Heal: {
                if (!a_e.measured || !(Pos(a_e.heal) > 0.0f) || !(Pos(a_target.hpMax) > 0.0f)) return w;
                const float missing = (std::max)(0.0f, a_target.hpMax - SpellWorthTerms::Fin(a_target.hp, 0.0f));
                w.onTarget = conc ? (std::min)(Pos(a_e.heal) * held, (std::max)(missing, Pos(a_e.heal))) : Pos(a_e.heal);   // UNCAPPED (a stream is let go when he is full)
                effect = (std::min)(Pos(a_e.heal) * held, missing);   // never more than is missing
                break;
            }
            case Prune::Nature::Control: {
                if (!a_e.measured || !(Pos(a_e.controlSec) > 0.0f)) return w;
                effect = ControlEffect(a_t, ControlHeldSec(a_t, a_e.controlSec, a_in.foeLifeSec), a_target);
                break;
            }
            case Prune::Nature::Buff:   effect = BuffEffect(a_t, a_in); break;
            case Prune::Nature::Ward:   effect = WardEffect(a_t, a_in, conc ? held : a_in.buffSec); break;
            case Prune::Nature::Summon: effect = SummonEffect(a_t, a_in, a_in.buffSec); break;
            default: return w;
            }
            if (!(effect >= 0.0f)) return w;
            w.seconds = secs;
            w.magicka = a_e.cost > 0.0f ? a_e.cost * held : 0.0f;   // a stream's cost is per second
            effect *= MagickaShare(a_t, w.magicka, secs, a_s.self.mp, (std::max)(0.0f, a_in.magickaRegenPerSec), a_in.fightSec);
            w.effect = effect;
            w.known = true;
            return w;
        }

    }

}
