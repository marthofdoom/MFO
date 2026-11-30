#pragma once
// logistics/PotionFx.h -- THE BENEFICIAL, NON-RESTORE EFFECTS OF A POTION, AND DRINKING ONE NAMED POTION (feat/buff-potions,
// ClickUp 1dfcuabd18f). The kinds and the one rule are in iaus/PotionBuff.h; this file is their engine side.
#include "PCH.h"
#include "State.h"            // FollowerState (BuffRolesFor)
#include "iaus/LootNeed.h"
#include "iaus/PotionBuff.h"
#include "iaus/Snapshot.h"     // ClassGate, BuffRolesFor (the pick)

#include <vector>

namespace MFO::Logistics {

    // The beneficial effects of a_potion by kind (resist, fortify, regen, invisibility, water breathing, cures): CATALOG FIRST (the
    // MFO.Synthesis patcher's schema-2 `fx` row, Catalog::PotionEffects: a catalogued potion's answer stands, even when it is empty, so a
    // drug the patcher saw stays empty), else the SAME rule read off the potion's own records at run time (ClassifyRuntime in PotionFx.cpp,
    // written to match the patcher's ClassifyFx in installer/MFO.Synthesis/Catalog.cs). Empty for a food, a poison, or any potion with a
    // Hostile or Detrimental effect (a drug: PotionIsDrug). Reads the form only; any thread.
    std::vector<Iaus::PotionFx> PotionBuffs(RE::AlchemyItem* a_potion);

    // IAUS looting (marth 2026-11-13: "Potions shoudl also read all effects, in fact food and drink as well"): the buff kinds of ANY
    // non-poison, non-drug ALCH, food and drink included -- the catalog row first, else the runtime rule PotionBuffs uses. Worker-safe
    // (reads the record only). logistics/LootNeed.cpp.
    std::vector<Iaus::PotionFx> ConsumableBuffs(RE::AlchemyItem* a_item);

    // THE ONE CONSUMABLE READER (feat/consumables; logistics/LootNeed.cpp): every beneficial effect of any ALCH (potion, food, drink), poisons and
    // drugs flagged hostile. The loot scorer, the carried-stock read, the IAUS kit (iaus/SpellBook.cpp) and the drink re-judge
    // (DrinkPotionForm) all read an item through this and nothing else. To classify a new kind of consumable edit it (or the catalog row /
    // ClassifyRuntime behind ConsumableBuffs). Any thread (form data only).
    Iaus::Consumable ReadConsumable(RE::AlchemyItem* a_alc);

    // WHAT HIS CLASS USES, FOR THE BUFF RULE (review N1 of bdad70d2: ONE roles reader). Both the IAUS unlock (iaus/Candidates.cpp Build ->
    // Snapshot::buffRoles) and the loot aim (ReadLootInv -> LootInv::buffRoles) call this and nothing else. a_gate = his SpellBook::GateFor. Classes ON for
    // him: his class (Snapshot.h BuffRolesFor); OFF: his loadout as the loot side reads it (ComputeWeaponRoles' melee / ranged, IsCasterFollower,
    // an act.sneak row in his tables), read only then. Worker (the logistics service / the IAUS pass): reads his FollowerState and InvSnap.
    Iaus::BuffRoles BuffRolesFor(RE::Actor* a_follower, const FollowerState& a_state, const Iaus::ClassGate& a_gate);

    // Drink the carried potion a_potion (FormID) NOW: ActorEquipManager::EquipObject, the same road DrinkBest takes (the AlchemyItem equip
    // path is the vanilla "drink"; v8 equip authority governs only ARMO / WEAP / AMMO / LIGH, and MFO files no ch.30 potion allowance, so
    // nothing refuses it: MAP.md "DRINK ROAD"). Refuses (false, nothing consumed): he cannot act (Actuation::CannotActReason), the form is
    // not a carried potion, food or drink the shared reader finds a beneficial effect in (a buff kind OR a restore; feat/consumables: a food is
    // eaten through this same road), or this item is still inside its own duration (no chain-drinking
    // the stack). Worker domain, like DrinkPotion.
    // true = EquipObject was ISSUED, not that the item was consumed: the carried count is recorded before the call and ConfirmDrinks proves
    // (or warns about) the decrement on the next pass.
    bool DrinkPotionForm(RE::Actor* a_follower, RE::FormID a_potion);

    // feat/consumables: reads back every drink DrinkPotionForm issued for this follower and logs CONSUMED (count dropped) or a WARN NOT CONSUMED
    // (it did not; no retry, no masking). Worker domain; called once per IAUS pass (scheduler/IausSource.cpp).
    void ConfirmDrinks(RE::Actor* a_follower);

    // Forgets the per-potion drink gates (ClearTransientState).
    void ClearBuffDrinks();
}
