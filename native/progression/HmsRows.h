#pragma once
// native/progression/HmsRows.h -- the BASE class H/M/S split. PURE (no engine header, no state): the DLL (progression/Hms.cpp HmsProfile) and the fight
// simulator (tools/iaus_sim/Dress.h SplitHms) compile this one text, so the simulator's followers are built on the rows that ship.
//
// Marth 2026-10-01: "the reshaping is a core feature, enhanced by the add on". A BASE fact the DLL owns, keyed by the resolved class ordinal
// (1 Melee / 2 Ranged / 3 Mage). Raw weights (normalized by HmsProfile) + primary pool (0=H 1=M 2=S). Initial numbers EQUAL the add-on's shipped
// defaults (MFO_GenerateESP.py PROG_CLASSES): marth to confirm. Supersedes the 2026-08-26 "no DLL default" ruling for this one item. The add-on
// REFINES through its declared ClassDef::hmsWeights / primaryPool, read by HmsProfile.

namespace MFO::ProgAllocator {

    struct BaseHmsRow { float w[3]; int primary; };
    inline constexpr BaseHmsRow kBaseHmsByClass[3] = {
        { { 60.0f,  5.0f, 35.0f }, 0 },   // 1 Melee  -- primary Health
        { { 40.0f,  5.0f, 55.0f }, 2 },   // 2 Ranged -- primary Stamina
        { { 15.0f, 80.0f,  5.0f }, 1 },   // 3 Mage   -- primary Magicka
    };

}
