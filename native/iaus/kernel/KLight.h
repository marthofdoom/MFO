#pragma once
// native/iaus/kernel/KLight.h -- who wants the dark and whom a light goes to, in the KERNEL SUBSET (GPU slice G4c1, Docs/research/2026-12/
// gpu-sim-plan.md 4 and 8; marth 2026-12-16, option A: one text, templated over the snapshot type).
// MOVED, NOT REWRITTEN from iaus/Light.h: WantsNow, WantsDark, WantsLightEnded, RecipientRank, MayEnd, InParty (the readers Generate.cpp calls;
// none reads EnvQuery). The namespace stays Iaus::Light, so every caller is unchanged; iaus/Light.h includes this file and keeps the host's
// light field (kernel/KLightField.h since G5b; CastTier is kernel/KDecide.h's). The only spelling changes: MFO_HD; a reader of a Combatant / Snapshot is
// a template over that type (kernel/KSnap.h's contract); WantsDark's tuning is a template parameter T (the DLL's Tuning, or any type with a float
// lightDarkHoldSec: G4c2's tuning view); InParty's std::any_of over the allies -> Kernel::AnyIdIn (the same first-match loop, kernel/KSnap.h).
#include "iaus/kernel/KCore.h"
#include "iaus/kernel/KSnap.h"

#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>   // std::declval (the constraint only)

namespace MFO::Iaus::Light {

    // ── who wants the dark ──
    // Right now: he sneaks (the player too), he is on a hide or a hidden step run, or he is invisible.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool WantsNow(const C& a_c) { return a_c.sneaking || a_c.hideRun || a_c.invisible; }
    // For a CAST at him: a stealth character always (marth: "simply never cast on stealth characters"), anybody else who wants it now or did a moment ago. The hold is the
    // one hysteresis between the cast and the decast: who stands up for a second is not lit, who crouches is decast at once.
    template <Kernel::CombatantContract C, class T>
        requires std::same_as<std::remove_cvref_t<decltype(std::declval<const T&>().lightDarkHoldSec)>, float>   // MFO-B1008: the hold is a float (Tuning, TuningView)
    [[nodiscard]] MFO_HD inline bool WantsDark(const C& a_c, const T& a_t) { return WantsNow(a_c) || a_c.sneakClass || a_c.darkAgoSec < a_t.lightDarkHoldSec; }
    // Whose light of OURS is ended (marth 11-24): a stealth class wants the dark whether he crouches or not, anybody else (the player too) while he wants it now.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline bool WantsLightEnded(const C& a_c) { return WantsNow(a_c) || a_c.sneakClass; }
    // Whom a light goes to: 0 the player, 1 a member in his view, 2 not known whether he is, 3 out of it.
    template <Kernel::CombatantContract C>
    [[nodiscard]] MFO_HD inline float RecipientRank(const C& a_c) { return a_c.isPlayer ? 0.0f : a_c.inPlayerView == Tri::Yes ? 1.0f : a_c.inPlayerView == Tri::Unknown ? 2.0f : 3.0f; }
    // A light of OURS that may be ended: cast by this party (the caller asks InParty), never the player's own and never an item's (LiveLight::fromItem).
    [[nodiscard]] MFO_HD inline bool MayEnd(const LiveLight& a_l, std::uint32_t a_playerId) { return a_l.spell != 0 && a_l.caster != 0 && a_l.caster != a_playerId && !a_l.fromItem; }
    template <Kernel::SnapContract S>
    [[nodiscard]] MFO_HD inline bool InParty(const S& a_s, std::uint32_t a_id) { return a_id != 0 && (a_id == a_s.self.id || Kernel::AnyIdIn(a_s.allies, a_id)); }

}
