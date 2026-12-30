// i18n/Strings_keys.h -- THE LIST of MFO's translatable display text. One X-macro
// line per string: MFO_STR(Id, "English default", argc). Included (with MFO_STR
// defined by the includer) by Strings.h (the K enum) and Strings.cpp (the
// defaults). NO include guard on purpose. Rules, because tools/i18n/gen_template.py
// parses this file line by line:
//   * ONE entry per line, ONE plain string literal (no adjacent-literal concatenation).
//   * `argc` is how many {1}..{argc} placeholders the template takes.
//   * A trailing `// ...` comment is the translator's hint and is copied into the
//     template. `// == Group ==` lines become group headers.
//   * The id is the stable key: it is spelled `$MFO_<Id>` in MFO_<LANGUAGE>.txt.
//     NEVER rename or renumber an id once shipped (a translator's file keys on it).
//   * Display text only. Gambit opcode strings (cond.*, act.*) are FROZEN and are
//     NOT keys: the editor shows Cond_<Op> / Act_<Op> labels, the opcode is what is saved.
//   * Do not put `{` or `}` in a default except as {N}.

// == Board window and footer ==
MFO_STR(Win_Title,          "Follower Overhaul", 0)   // the window title bar
MFO_STR(Win_Header,         "Field Orders", 0)        // the big header inside the window
MFO_STR(Ft_Picker,          "[A]/E pick   [B]/Esc back   d-pad to move", 0)   // footer while a list is open
MFO_STR(Ft_Main,            "[A]/E open list   [B]/Esc back-or-close   [LB]/[RB] follower   [View] tab   [Y] toggle line   d-pad move   -   Skin in MCM", 0)   // footer hint line

// == Words ==
MFO_STR(Word_Unset,         "(unset)", 0)   // a rule slot with nothing picked
MFO_STR(Word_Health,        "H", 0)         // short form in the vitals tooltip. Other languages: the game's own word is used if you leave this out
MFO_STR(Word_Magicka,       "M", 0)         // short form in the vitals tooltip
MFO_STR(Word_Stamina,       "S", 0)         // short form in the vitals tooltip

// == HUD strip (always on screen, no input) ==
MFO_STR(Hud_EvalNever,      "[eval: NEVER RAN]", 0)
MFO_STR(Hud_Eval,           "[eval {1} tk {2}ms]", 2)   // {1}=evaluator ticks, {2}=milliseconds per tick
MFO_STR(Hud_Session,        "| session {1} kill  {2} rap  {3}/hr", 3)   // {1}=kills, {2}=rapport earned this session, {3}=rapport per hour
MFO_STR(Hud_RankTotal,      "R{1} {2} total", 2)   // {1}=rank, {2}=lifetime rapport
MFO_STR(Hud_NoFollowers,    "no followers", 0)
MFO_STR(Hud_GlyphCombat,    "[C]", 0)   // combat marker, keep it short
MFO_STR(Hud_GlyphLooting,   "[L]", 0)   // looting marker, keep it short
MFO_STR(Hud_GlyphTrading,   "[T]", 0)   // trading marker, keep it short

// == Followers tab ==
MFO_STR(Fk_Tab,             "Followers", 0)
MFO_STR(Fk_Tracked,         "{1} tracked  (active + retained)", 1)   // {1}=how many followers
MFO_STR(Fk_ColFollower,     "Follower", 0)
MFO_STR(Fk_ColState,        "State", 0)
MFO_STR(Fk_ColRapport,      "Rapport", 0)
MFO_STR(Fk_ColRank,         "Rank", 0)
MFO_STR(Fk_ColSlots,        "Slots", 0)
MFO_STR(Fk_ColVitals,       "H/M/S", 0)   // health / magicka / stamina bars
MFO_STR(Fk_ColDist,         "Dist", 0)    // distance to you
MFO_STR(Fk_TipMfoOn,        "MFO ON -- managing this follower", 0)
MFO_STR(Fk_TipMfoOff,       "MFO OFF -- follower left vanilla (no gambits, logistics, or equip)", 0)
MFO_STR(Fk_StateRetained,   "retained", 0)
MFO_STR(Fk_StateSummon,     "summon", 0)
MFO_STR(Fk_StateCombat,     "In Combat", 0)
MFO_STR(Fk_StateLooting,    "Looting", 0)
MFO_STR(Fk_StateTrading,    "Trading", 0)
MFO_STR(Fk_StateFollowing,  "following", 0)
MFO_STR(Fk_StateErrand,     "On an errand", 0)   // State column / HUD: off the roster in town mode with an errand running (detail line under his name)
MFO_STR(Fk_StateAway,       "Away", 0)   // State column / HUD: off the roster in town mode, nothing more known
MFO_STR(Fk_LocWithYou,       "with you", 0)   // Followers tab: shown after his name when he is in your cell
MFO_STR(Fk_Gold,             "{1} gold", 1)   // Followers tab: under his name while you are in a town. {1}=the gold he carries
MFO_STR(Fk_TipVitalLine,    "{1} {2} / {3}", 3)   // one line of the vitals tooltip. {1}=H/M/S word, {2}=current, {3}=max
MFO_STR(Fk_ColRoster,       "Roster", 0)   // column with the remove-from-roster button
MFO_STR(Fk_Remove,          "remove", 0)   // the remove-from-roster button (arms the confirm below the table)
MFO_STR(Fk_TipRemove,       "Remove from MFO's roster: deletes all MFO data for this follower and undoes MFO's changes to them", 0)
MFO_STR(Fk_TipRemoveFollowing, "Only a follower who is not following can be removed (one told to wait or left in another place still counts as following). Dismiss them first, or untick MFO to keep them unmanaged.", 0)
MFO_STR(Fk_RemoveConfirm,   "This deletes all MFO data for {1}, including progression. Cannot be undone.", 1)   // {1}=follower name
MFO_STR(Fk_RemoveYes,       "Remove", 0)   // the confirm button
MFO_STR(Fk_RemoveNo,        "Cancel", 0)

// == Classes tab ==
MFO_STR(Cl_Tab,             "Classes", 0)
MFO_STR(Cl_NoFollower,      "No active follower. Recruit one to give him a class.", 0)
MFO_STR(Cl_Off,             "No class equipped. His gambits are his own. Equip one below.", 0)
MFO_STR(Cl_Current,         "Class: {1}", 1)   // {1}=the equipped class name
MFO_STR(Cl_Note,            "Switching is free and instant between unlocked classes. Each class remembers its own gambit tables. A class is mastered at its level cap.", 0)
MFO_STR(Cl_Tier,            "Tier {1}", 1)   // {1}=1..5, a section heading
MFO_STR(Cl_ColClass,        "Class", 0)
MFO_STR(Cl_ColLevel,        "Level", 0)
MFO_STR(Cl_ColState,        "State", 0)
MFO_STR(Cl_Level,           "Lv {1}/{2}", 2)   // {1}=level, {2}=level cap
MFO_STR(Cl_LevelNone,       "no level", 0)   // Dragonborn has no level
MFO_STR(Cl_Xp,              "{1} XP", 1)   // {1}=class XP points
MFO_STR(Cl_HudXp,          "{1}/{2} XP", 2)   // combat HUD class line: {1}=class XP points, {2}=points for the next level
MFO_STR(Cl_HudMastered,    "mastered", 0)   // combat HUD class line: at the level cap
MFO_STR(Cl_Equipped,        "Equipped", 0)
MFO_STR(Cl_Mastered,        "Mastered", 0)
MFO_STR(Cl_PassiveFull,     "passive: full", 0)
MFO_STR(Cl_PassiveQuarter,  "passive: 1/4", 0)
MFO_STR(Cl_Locked,          "Locked", 0)
MFO_STR(Cl_Unlocked,        "Unlocked", 0)
MFO_STR(Cl_ReqAll,          "Needs mastery of: {1}", 1)   // {1}=comma list of class names
MFO_STR(Cl_ReqNOf,          "{1} of: {2}", 2)   // {1}=how many, {2}=comma list of class names
MFO_STR(Cl_Equip,           "Equip", 0)
MFO_STR(Cl_Switch,          "Switch", 0)
MFO_STR(Cl_Unequip,         "Classes off", 0)   // takes the class off this follower
MFO_STR(Cl_TipUnequip,      "Take his class off. His own gambit tables from before he had a class come back.", 0)
MFO_STR(Cl_Reset,           "Reset to class defaults", 0)
MFO_STR(Cl_TipResetNone,    "This class ships no default gambit set yet, so there is nothing to reset to.", 0)
MFO_STR(Cl_ResetTitle,      "Reset gambits", 0)
MFO_STR(Cl_ResetBody,       "{1}'s combat gambits go back to the {2} defaults. Edits to this class's combat table are lost.", 2)   // {1}=follower, {2}=class
MFO_STR(Cl_ResetYes,        "Reset", 0)   // the confirm button
MFO_STR(Cl_ResetNo,         "Cancel", 0)
MFO_STR(Cl_TeachBtn,        "Teach spells", 0)   // batch I item 7: opens the Teach Spells page (mage-line followers)
MFO_STR(Cl_TeachTitle,      "Teach spells", 0)
MFO_STR(Cl_TeachNote,       "Spell tomes in your pack that {1} does not know and that his combat AI would use as {2}. Teaching destroys the tome. A spell the AI could not weigh for his class is not listed.", 2)   // {1}=follower, {2}=class
MFO_STR(Cl_TeachNone,       "No tome in your pack teaches {1} a spell his combat AI would use.", 1)   // {1}=follower
MFO_STR(Cl_TeachBlocked,    "{1}: his combat AI does not use it for now. It is a hostile spell that leaves a lingering hazard round him, and his AI cannot weigh that safely yet. A gambit rule can still use it.", 1)   // {1}=the spell; greyed row
MFO_STR(Cl_TeachClose,      "Close", 0)
MFO_STR(Cl_TipReadOnly,     "The class save is read-only this session (it came from a newer version of the mod), so classes cannot be changed.", 0)
MFO_STR(Cl_ComingLater,     "Coming later", 0)   // a class above Classes::kMaxChoosableTier: greyed, not pickable
MFO_STR(Cl_ComingLaterCards, "Coming later: {1}", 1)   // tooltip only; {1}=the plan cards the class still waits on (e.g. G5, G6)
MFO_STR(Cl_TipClassPick,    "Turned off while a class is equipped: the class sets his stance (see the Classes tab).", 0)

// == Gambits tab ==
MFO_STR(Gb_Tab,             "Gambits", 0)
MFO_STR(Gb_NoFollower,      "No active follower. Recruit one to edit gambits.", 0)
MFO_STR(Gb_Rank,            "rank {1}", 1)   // {1}=the follower's rank
MFO_STR(Gb_ClassBtn,        "Class: {1}", 1)   // {1}=Auto / Melee / Ranged / Mage
MFO_STR(Gb_SwitchHint,      "[LB]/[RB] change follower", 0)
MFO_STR(Gb_PageCombat,      "Combat", 0)
MFO_STR(Gb_PageLogistics,   "Logistics", 0)
MFO_STR(Gb_SlotsUsed,       "{1} / {2} slots used", 2)   // {1}=rules in use, {2}=slots available
MFO_STR(Gb_PickHint,        "d-pad move   [A]/E pick   [B]/Esc back", 0)   // top of every list
MFO_STR(Gb_TitleClass,      "Combat class", 0)
MFO_STR(Gb_ClassAuto,       "Auto", 0)
MFO_STR(Gb_ClassMelee,      "Melee", 0)
MFO_STR(Gb_ClassRanged,     "Ranged", 0)
MFO_STR(Gb_ClassMage,       "Mage", 0)
MFO_STR(Gb_HelmBtn,         "Helmets: {1}", 1)   // {1}=Default (on) / Default (off) / Wear / Never. The per-follower helmet button
MFO_STR(Gb_TitleHelm,       "Wear helmets", 0)   // list title for the per-follower helmet override
MFO_STR(Gb_HelmDefaultOn,   "Default (on)", 0)   // follows the MCM "Wear helmets" switch, which is on
MFO_STR(Gb_HelmDefaultOff,  "Default (off)", 0)  // follows the MCM "Wear helmets" switch, which is off
MFO_STR(Gb_HelmWear,        "Wear", 0)           // this follower always wears helmets
MFO_STR(Gb_HelmNever,       "Never", 0)          // this follower never wears helmets
MFO_STR(Gb_IausBtn,         "Sentient AI: {1}", 1)   // {1}=On / Off. The per-follower IAUS combat switch (Gambits tab header, both pages, next to Helmets)
MFO_STR(Gb_IausOn,          "On", 0)
MFO_STR(Gb_IausOff,         "Off", 0)
MFO_STR(Gb_TipIaus,         "On: this follower scores every action he could take in a fight and picks the best one, instead of walking his combat gambits in order. His combat gambits are not used while this is on. Off by default. The switch is saved with the follower. With it on he also picks what to loot by what he needs to carry.", 0)
MFO_STR(Gb_TipIausOff,      "Sentient AI is turned off for all followers in the MCM (Combat & Casting). His own choice is kept and comes back when it is turned on again.", 0)
MFO_STR(Gb_IausThinkTitle,  "Thinking", 0)   // header of the IAUS decision panel
MFO_STR(Gb_IausThinkNone,   "No decision yet. This fills in during a fight.", 0)
MFO_STR(Gb_IausThinkStale,  "Last decision, {1} s ago (not in a fight now)", 1)
MFO_STR(Gb_IausThinkNote,   "His combat gambits below are not used while Sentient AI is on.", 0)
MFO_STR(Gb_IausThinkDoing,  "Doing: {1}", 1)   // {1}=the winning action
MFO_STR(Gb_IausThinkHold,   "Keeping his current action: {1}", 1)   // {1}=the action he is committed to
MFO_STR(Gb_IausThinkIdle,   "Nothing scores above {1}, so he is left to his own AI.", 1)   // {1}=the act floor
MFO_STR(Gb_IausThinkRank,   "Rapport rank {1}, {2} s on this action", 2)
MFO_STR(Gb_When,            "When (target / condition)", 0)   // column header and list title
MFO_STR(Gb_Value,           "Value", 0)    // column header and list title
MFO_STR(Gb_Do,              "Do (action)", 0)   // column header and list title
MFO_STR(Gb_Spell,           "Spell", 0)    // column header and list title
MFO_STR(Gb_Target,          "Target", 0)   // column header and list title
MFO_STR(Gb_ColOn,           "On", 0)
MFO_STR(Gb_TitleFoe,        "Foe:", 0)           // the submenu row and its title
MFO_STR(Gb_TitleSelf,       "Self:", 0)          // the Self: submenu row and its title (the follower's own conditions)
MFO_STR(Gb_TitlePlayer,     "Player:", 0)        // the Player: submenu row and its title (the player's conditions)
MFO_STR(Gb_TitleAlly,       "Ally:", 0)          // the Ally: submenu row and its title (a teammate's conditions)
MFO_STR(Gb_TitleLootPotions,"Loot potions:", 0)  // the submenu row and its title
MFO_STR(Gb_TitleLootMisc,   "Loot misc:", 0)     // the submenu row and its title
MFO_STR(Gb_WhenRow,         "When {1}", 1)   // {1}=the condition label
MFO_STR(Gb_DoRow,           "-> {1}", 1)     // {1}=the action label
MFO_STR(Gb_FmtPct,          "{1}%", 1)       // a percent value, {1}=the number
MFO_STR(Gb_FmtDist,         "{1}u", 1)       // a distance value in game units, {1}=the number
MFO_STR(Gb_Cooldown,        "Cooldown", 0)   // title of the per-rule cooldown list (power-attack rows)
MFO_STR(Gb_CooldownCell,    "Cooldown {1}", 1)   // the rule-row cell on a power-attack row, {1}=Gb_FmtSec or Gb_CooldownNone
MFO_STR(Gb_CooldownNone,    "none", 0)       // no cooldown on this rule
MFO_STR(Gb_FmtSec,          "{1} s", 1)      // a time in seconds, {1}=the number
MFO_STR(Gb_PickSpell,       "(pick spell)", 0)
MFO_STR(Gb_LastFail,        "last: {1}", 1)   // tooltip, {1}=why the last cast failed
MFO_STR(Gb_NoSpells,        "No spells known, no spellbooks carried", 0)
MFO_STR(Gb_SchoolAlteration, "Alteration", 0)   // spell picker group headers
MFO_STR(Gb_SchoolConjuration, "Conjuration", 0)
MFO_STR(Gb_SchoolDestruction, "Destruction", 0)
MFO_STR(Gb_SchoolIllusion,  "Illusion", 0)
MFO_STR(Gb_SchoolRestoration, "Restoration", 0)
MFO_STR(Gb_SchoolOther,     "Other", 0)
MFO_STR(Gb_TeachHeader,     "Teach from spellbook (consumes it):", 0)
MFO_STR(Gb_TeachArmed,      "{1}  Teach? This DESTROYS the book.", 1)   // {1}=spell name. Shown after the first click
MFO_STR(Gb_Spellbook,       "{1}  (spellbook)", 1)   // {1}=spell name
MFO_STR(Gb_MagickaCost,     "Magicka cost: {1}", 1)
MFO_STR(Gb_WhatItDoes,      "What it does:", 0)
MFO_STR(Gb_SubjAuto,        "Auto", 0)   // target column when MFO picks who
MFO_STR(Gb_SubjAutoInfer,   "Auto (infer from spell)", 0)   // in the target list
MFO_STR(Gb_SubjAutoUndeclared, "Auto: unknown use, set the target to Enemy, Ally or Self", 0)   // target column for an AUTO rule whose spell record does not say who it is for
MFO_STR(Gb_SpellNatureHint, "{1}  (set the target to Enemy, Ally or Self)", 1)   // {1}=spell name. Spell list entry whose record does not say who it is for
MFO_STR(Gb_SubjAlly,        "Ally: Nearest", 0)
MFO_STR(Gb_SubjEnemy,       "Enemy (gambit target)", 0)   // target list: the foe the follower's targeting gambits commanded
MFO_STR(Gb_SubjSelf,        "Self", 0)   // target list: the casting follower himself
MFO_STR(Gb_SubjPlayer,      "Player", 0)   // only if the game gives no player name
MFO_STR(Gb_SubjGone,        "(follower gone)", 0)
MFO_STR(Gb_Up,              "up", 0)       // small button, keep it short
MFO_STR(Gb_Down,            "dn", 0)       // small button, keep it short
MFO_STR(Gb_Del,             "del", 0)      // small button, keep it short
MFO_STR(Gb_DelSure,         "sure?", 0)    // the del button after one click
MFO_STR(Gb_FullRules,       "Full rules (read-only). Top wins.", 0)
MFO_STR(Gb_SumWhen,         "{1}.  When {2}", 2)       // {1}=line number, {2}=condition
MFO_STR(Gb_SumWhenVal,      "{1}.  When {2} {3}", 3)   // {1}=line number, {2}=condition, {3}=value (50% / 3 / 500u)
MFO_STR(Gb_SumCast,         "{1} ({2})", 2)   // {1}=action, {2}=spell name
MFO_STR(Gb_SumOff,          "{1}   ->   {2}   [off]", 2)   // {1}=when part, {2}=do part, for a switched-off line
MFO_STR(Gb_SumArrow,        "->", 0)
MFO_STR(Gb_AddRule,         "+ Add rule", 0)
MFO_STR(Gb_AllUsed,         "All {1} slots used. More unlock with rapport.", 1)   // {1}=slots
MFO_STR(Gb_FooterHelp,      "Highlight a slot and press [A]/E to open its list. [Y] toggles the highlighted line. Top rule wins.", 0)

// == Spell effect line (shown in the spell tooltip) ==
MFO_STR(Spell_For,          "for {1}s", 1)   // {1}=duration in seconds
MFO_STR(Spell_In,           "in {1}ft", 1)   // {1}=area in feet

// == Progression tab (the Field Orders board, hosted tab) ==
MFO_STR(Pg_NoFollower, "No active follower. Recruit one to manage progression.", 0)
MFO_STR(Pg_Level, "level {1}", 1)   // {1}=the follower's level
MFO_STR(Pg_NotEnrolled, "not enrolled", 0)
MFO_STR(Pg_ChooseTitle, "Choose a class", 0)   // list title
MFO_STR(Pg_ClassHint, "Skills auto-scale to level by class; perks stay yours to pick.", 0)
MFO_STR(Pg_NoClasses, "(no classes declared by the addon)", 0)
MFO_STR(Pg_CannotProgress, "{1} cannot progress: {2}.", 2)   // {1}=follower name, {2}=the reason (comes from the game data, may stay English)
MFO_STR(Pg_NotEnrolledMsg, "{1} is not enrolled. Pick a class to begin -- no skills are touched until you do.", 1)   // {1}=follower name
MFO_STR(Pg_ChooseBtn, "Choose class...", 0)
MFO_STR(Pg_PerkPoints, "Perk points: {1}", 1)   // {1}=points to spend
MFO_STR(Pg_CraftPoints, "Craft perks: {1}", 1)   // {1}=crafting points to spend (Smithing, Alchemy, Enchanting)
MFO_STR(Pg_NoneToSpend, "None to spend: 1 point per {1} levels -- level {2} has earned {3}, and {4} are already spent.", 4)   // {1}=levels per point, {2}=level, {3}=points earned, {4}=points spent
MFO_STR(Pg_PerPoint, "1 perk point per {1} levels. Pick a skill to open its tree.", 1)   // {1}=levels per point
MFO_STR(Pg_Syncing, "syncing follower state...", 0)
MFO_STR(Pg_Manual, "Manual skill points", 0)   // checkbox
MFO_STR(Pg_ManualTip, "Manual OVERRIDE: while ON, this follower earns {1} skill\npoints per level for YOU to place -- INSTEAD OF automatic\nclass-based skill growth, never on top of it. Toggle OFF\nto resume auto growth. For mage or multiclass builds the\nclass weights won't serve.", 1)   // tooltip, {1}=skill points per level. \n is a line break
MFO_STR(Pg_SkillPoints, "Skill points: {1}", 1)   // {1}=pooled points
MFO_STR(Pg_ManualNote, "replaces auto growth -- select a skill to apply (+1 base, cap {1})", 1)   // {1}=the skill cap
MFO_STR(Pg_ColSkill, "Skill", 0)   // column header
MFO_STR(Pg_ColLevel, "Level", 0)   // column header
MFO_STR(Pg_ColPerks, "Perks", 0)   // column header
MFO_STR(Pg_SkillsSyncing, "skill levels syncing...", 0)
MFO_STR(Pg_SkillFallback, "(skill)", 0)
MFO_STR(Pg_ToSpend, "{1} to spend", 1)   // {1}=perk points. Keep it short, it sits in a narrow column
MFO_STR(Pg_NoTree, "no tree", 0)   // keep it short, it sits in a narrow column
MFO_STR(Pg_SkillBase, "base {1} (manual +{2})  |  {3} point(s) pooled", 3)   // {1}=base level, {2}=manual points added, {3}=pooled points
MFO_STR(Pg_Apply, "Apply 1 skill point  ({1} -> {2})", 2)   // {1}=level now, {2}=level after
MFO_STR(Pg_NoPooled, "no pooled points", 0)
MFO_STR(Pg_AtCap, "at the skill cap", 0)
MFO_STR(Pg_OpenTree, "Open perk tree", 0)
MFO_STR(Pg_TreePoints, "--  {1} point(s)", 1)   // {1}=perk points to spend
MFO_STR(Pg_TreePointsCraft, "--  {1} point(s), {2} craft point(s)", 2)   // {1}=perk points to spend, {2}=crafting points to spend (a crafting tree)
MFO_STR(Pg_ShowMarginal, "Show marginal", 0)   // checkbox
MFO_STR(Pg_TreeHint, "d-pad move  [A] node  [LB]/[RB] zoom  [Y] next tree  [View] marginal  [B]/Esc back", 0)
MFO_STR(Pg_NothingUseful, "Nothing in this tree is useful to a follower -- [View] shows marginal perks.", 0)
MFO_STR(Pg_TipOwned, "{1} -- rank {2}/{3} (allocated by MFO)", 3)   // {1}=perk, {2}=rank owned, {3}=ranks in the perk
MFO_STR(Pg_TipNative, "{1} -- granted by your load order", 1)   // {1}=perk
MFO_STR(Pg_TipTake, "{1} -- [A] take rank {2} (1 point)", 2)   // {1}=perk, {2}=the rank you would take
MFO_STR(Pg_TipLocked, "{1} -- locked: {2}", 2)   // {1}=perk, {2}=why (comes from the game data, may stay English)
MFO_STR(Pg_PointsAvail, "{1} perk point(s) available", 1)   // {1}=points
MFO_STR(Pg_PointsAvailCraft, "{1} perk point(s), {2} craft point(s) available", 2)   // {1}=perk points, {2}=crafting points (a crafting node)
MFO_STR(Pg_Marginal, "marginal for followers", 0)
MFO_STR(Pg_RankLine, "rank {1}: {2}{3}", 3)   // {1}=rank number, {2}=the skill requirement, {3}=empty or the owned note
MFO_STR(Pg_NoSkillReq, "no skill requirement", 0)
MFO_STR(Pg_Owned, "[owned]", 0)
MFO_STR(Pg_Native, "Granted by your load order -- MFO leaves it untouched.", 0)
MFO_STR(Pg_FullyAlloc, "Fully allocated ({1}/{2}).", 2)   // {1}=ranks owned, {2}=ranks in the perk
MFO_STR(Pg_Take, "Take rank {1}  (1 perk point)", 1)   // {1}=the rank you take
MFO_STR(Pg_LockedMsg, "Locked: {1}", 1)   // {1}=why (comes from the game data, may stay English)
MFO_STR(Pg_LockedPlain, "Locked.", 0)
MFO_STR(Pg_VanReq, "vanilla Smithing tree: needs {1}", 1)   // {1}=what is missing, built from Pg_VanSkill / Pg_VanAnd / Pg_VanOr
MFO_STR(Pg_VanSkill, "{1} (have {2})", 2)   // {1}=the skill requirement such as "Smithing 50", {2}=the follower's current skill
MFO_STR(Pg_VanAnd, "{1} and {2}", 2)   // joins the missing skill and the missing perk
MFO_STR(Pg_VanOr, "{1} or {2}", 2)   // joins alternative prerequisite perks (either one is enough)
MFO_STR(Pg_SyncingShort, "syncing...", 0)
MFO_STR(Pg_CloseHint, "[B]/Esc close", 0)
MFO_STR(Pg_Respec, "Respec", 0)   // button
MFO_STR(Pg_RespecFree, "refund all perks, free (one time)  |  d-pad move   [A] open skill tree   [B] back", 0)
MFO_STR(Pg_RespecCost, "refund all perks, -{1} rapport  |  d-pad move   [A] open skill tree   [B] back", 1)   // {1}=rapport lost
MFO_STR(Pg_RespecTitle, "Respec?", 0)   // popup title
MFO_STR(Pg_RespecBodyFree, "Every perk MFO allocated to {1} is removed and its points refunded. This one is free (one time): no rapport is lost.", 1)   // {1}=follower name
MFO_STR(Pg_RespecBodyCost, "Every perk MFO allocated to {1} is removed and its points refunded. They will resent the reset: -{2} rapport.", 2)   // {1}=follower name, {2}=rapport lost
MFO_STR(Pg_Confirm, "Confirm respec", 0)
MFO_STR(Pg_Cancel, "Cancel", 0)   // If you leave this out in a translated game, the game's own Cancel word is used

// == Gambit conditions ("When ...") ==
MFO_STR(Cond_Always, "Always", 0)
MFO_STR(Cond_SelfHpBelow, "Self: HP below", 0)
MFO_STR(Cond_SelfMpBelow, "Self: Magicka below", 0)
MFO_STR(Cond_SelfSpBelow, "Self: Stamina below", 0)
MFO_STR(Cond_PlayerHpBelow, "Player: HP below", 0)
MFO_STR(Cond_FoeLowestHp, "Foe: Lowest HP", 0)
MFO_STR(Cond_FoeHpBelow, "Foe: HP below", 0)
MFO_STR(Cond_FoeHighestHp, "Foe: Highest HP", 0)
MFO_STR(Cond_FoeHighestLevel, "Foe: Highest level", 0)
MFO_STR(Cond_FoeAny, "Foe: Nearest", 0)
MFO_STR(Cond_FoeWithinRange, "Foe: Target within", 0)
MFO_STR(Cond_FoeBeyondRange, "Foe: Target beyond", 0)
MFO_STR(Cond_FoeAttackingPlayer, "Foe: Targeting player", 0)
MFO_STR(Cond_FoeAttackingMe, "Foe: Targeting me", 0)
MFO_STR(Cond_FoeAttackingMeMelee, "Foe: Targeting me (melee)", 0)
MFO_STR(Cond_FoeAttackingMeRanged, "Foe: Targeting me (ranged)", 0)
MFO_STR(Cond_FoeIsUndead, "Foe: Undead", 0)
MFO_STR(Cond_FoeIsDragon, "Foe: Dragon", 0)
MFO_STR(Cond_FoeIsDragonFlying, "Foe: Dragon flying", 0)   // a dragon that is in the air (taking off, cruising, hovering)
MFO_STR(Cond_FoeIsDragonLanded, "Foe: Dragon landed", 0)   // a dragon that is on the ground (or perched, or coming down to land)
MFO_STR(Cond_FoeIsDaedra, "Foe: Daedra", 0)   // Banish, Expel
MFO_STR(Cond_FoeIsSummoned, "Foe: Summoned", 0)   // a conjured or reanimated creature (Banish, Dispel)
MFO_STR(Cond_FoeIsMechanical, "Foe: Mechanical", 0)
MFO_STR(Cond_FoeIsUnholy, "Foe targeted: Unholy", 0)   // the foe the follower is fighting is one the load order's silver weapons hurt more (undead, werewolves, vampires, ...)
MFO_STR(Cond_FoeAttackingAlly, "Foe: Targeting an ally", 0)   // the nearest foe whose target is the player, a teammate or a summon they command, but not this follower
MFO_STR(Cond_FoeAttackingMySummon, "Foe: Targeting my summon", 0)   // the nearest foe whose target is a creature or thrall this follower commands
MFO_STR(Cond_CorpseWithin, "Corpse: Within", 0)   // a dead humanoid within this many units; a "Cast at target" rule raises it (a Reanimate spell)
MFO_STR(Cond_FoeIsCaster, "Foe: Spellcaster", 0)
MFO_STR(Cond_FoeIsRanged, "Foe: Ranged", 0)
MFO_STR(Cond_FoeWeakerThanMe, "Foe: Weaker than me", 0)
MFO_STR(Cond_FoeStrongerThanMe, "Foe: Stronger than me", 0)
MFO_STR(Cond_FoeBlocking, "Foe: Blocking", 0)
MFO_STR(Cond_FoeFleeing, "Foe: Fleeing", 0)
MFO_STR(Cond_FoeWeakFire, "Foe: Weak to fire", 0)
MFO_STR(Cond_FoeWeakFrost, "Foe: Weak to frost", 0)
MFO_STR(Cond_FoeWeakShock, "Foe: Weak to shock", 0)
MFO_STR(Cond_FoeMultipleWithin, "Foe: Multiple within", 0)
MFO_STR(Cond_FoeCountAtLeast, "Foe: Count at least", 0)
MFO_STR(Cond_SelfHpAbove, "Self: HP above", 0)
MFO_STR(Cond_SelfMpAbove, "Self: Magicka above", 0)
MFO_STR(Cond_SelfSpAbove, "Self: Stamina above", 0)
MFO_STR(Cond_AllyHpBelow, "Ally: HP below", 0)
MFO_STR(Cond_SelfLowHealthPotion, "Health potions below", 0)
MFO_STR(Cond_SelfLowStaminaPotion, "Stamina potions below", 0)
MFO_STR(Cond_SelfLowMagickaPotion, "Magicka potions below", 0)
MFO_STR(Cond_SelfOutOfArrows, "Arrows below", 0)
MFO_STR(Cond_SelfOutOfBolts, "Bolts below", 0)
MFO_STR(Cond_IsInterior, "In an interior", 0)
MFO_STR(Cond_IsNight, "At night", 0)
MFO_STR(Cond_Dark, "In the dark", 0)
MFO_STR(Cond_SelfUnderwater, "Self: Underwater", 0)   // the water is over the follower's head (Waterbreathing)
MFO_STR(Cond_SelfPoisoned, "Self: Poisoned", 0)   // a poison is working on the follower (Cure Poison)
MFO_STR(Cond_SelfHasSummon, "Self: Summon active", 0)   // the follower commands at least one living summoned creature or raised thrall
MFO_STR(Cond_SelfNoSummon, "Self: No summon active", 0)   // the follower commands no living summon (the "summon when none is out" rule)
MFO_STR(Cond_AllyDowned, "Ally: Downed", 0)   // the nearest ally who is bleeding out or down (a revive or heal target)
MFO_STR(Cond_AllyParalysed, "Ally: Paralysed", 0)   // the nearest paralysed ally
MFO_STR(Cond_AllyPoisoned, "Ally: Poisoned", 0)   // the nearest poisoned ally (Cure Poison)
MFO_STR(Cond_AllyUnderwater, "Ally: Underwater", 0)   // the nearest ally with the water over his head (Waterbreathing)
MFO_STR(Cond_PlayerSneaking, "Player: Sneaking", 0)   // the player is sneaking (Muffle, Invisibility)
MFO_STR(Cond_SelfCarryWeightAbove, "Self: Carry weight above", 0)

// == Gambit actions ("Do ...") ==
MFO_STR(Act_Wait, "Wait", 0)
MFO_STR(Act_CastSelf, "Cast on self", 0)
MFO_STR(Act_CastTarget, "Cast on target", 0)
MFO_STR(Act_Attack, "Attack", 0)
MFO_STR(Act_Exploit, "Use its weakness", 0)   // the follower picks the spell of his (or his silver) that the chosen foe is weakest to. Needs a Foe condition; skipped when nothing fits
MFO_STR(Act_DrinkHealthPotion, "Drink health potion", 0)
MFO_STR(Act_DrinkStaminaPotion, "Drink stamina potion", 0)
MFO_STR(Act_DrinkMagickaPotion, "Drink magicka potion", 0)
MFO_STR(Act_EquipRanged, "Equip ranged weapon", 0)
MFO_STR(Act_EquipMelee, "Equip melee weapon", 0)
MFO_STR(Act_EquipSilver, "Switch to silver weapon", 0)   // puts the follower's best silver weapon in the main hand; the main weapon comes back after
MFO_STR(Act_Taunt, "Taunt", 0)   // plays a taunt animation, then nearby foes roll to turn on this follower for a while. Only offered with a melee weapon in the right hand
MFO_STR(Act_PowerAttack, "Power attack", 0)
MFO_STR(Act_Flee, "Flee to player", 0)
MFO_STR(Act_Block, "Block", 0)   // the follower holds his guard up for a few seconds. Needs a shield, or a melee weapon with a free left hand
MFO_STR(Act_Sneak, "Sneak", 0)   // the follower crouches into sneak and stays in it while this rule holds
MFO_STR(Act_LootArrows, "Loot arrows", 0)
MFO_STR(Act_LootBolts, "Loot bolts", 0)
MFO_STR(Act_LootPotions, "Loot potions (any)", 0)
MFO_STR(Act_LootHealthPotion, "Loot health potions", 0)
MFO_STR(Act_LootStaminaPotion, "Loot stamina potions", 0)
MFO_STR(Act_LootMagickaPotion, "Loot magicka potions", 0)
MFO_STR(Act_LootEquipment, "Loot better equipment", 0)
MFO_STR(Act_LootGold, "Loot gold", 0)
MFO_STR(Act_LootJewelry, "Loot jewellery", 0)
MFO_STR(Act_LootSoulGems, "Loot soul gems", 0)
MFO_STR(Act_LootLockpicks, "Loot lockpicks", 0)
MFO_STR(Act_LootIngredients, "Loot ingredients", 0)
MFO_STR(Act_LootValuables, "Loot valuables and gold (to sell)", 0)
MFO_STR(Act_LootMuseum, "Loot museum items", 0)
MFO_STR(Act_Steal, "Steal (only unseen)", 0)   // takes OWNED loose items, only when nobody can see him or the player (Thief line)
MFO_STR(Notice_OffClassWeapon, "{1} has no weapon of his class and fights with {2}: his damage is halved.", 2)   // card G16; {1}=the follower, {2}=the weapon
MFO_STR(Act_PickLocks, "Pick nearby locks", 0)   // opens nearby locked chests with his lockpicks; an owned lock only when nobody sees
MFO_STR(Act_EquipTorch, "Equip torch", 0)
MFO_STR(Act_CastPlayer, "Cast on player", 0)

// == Perk descriptions, owner perspective ==
MFO_STR(Pk_TargetsSelf, "Affects: {1}", 1)   // {1}=the follower's name
MFO_STR(Pk_TargetsParty, "Affects: nearby allies, you included, not {1}", 1)   // {1}=the follower's name
MFO_STR(Pk_PlayerOnlyPart, "part player-only", 0)   // shown under a perk some of whose effects only work for the player
MFO_STR(Pk_RwOn, "1", 0)   // "1" = rewrite the perk text with the patterns below. A language that does not supply the patterns sets this to 0 and gets only the targets line
MFO_STR(Pk_RwPlayer, "the player", 0)   // the phrase that means "the perk's owner" in the game's perk text; replaced by the follower's name
MFO_STR(Pk_RwAllies, "your followers|your allies|your companions|your teammates", 0)   // phrases separated by |; each becomes the next key
MFO_STR(Pk_RwAlliesTo, "allies (you included)", 0)
MFO_STR(Pk_RwPairs, "you are=>they are|you were=>they were|you have=>they have|yourself=>themself|your=>their", 0)   // from=>to pairs separated by |, whole words, case kept
MFO_STR(Pk_RwYouSubj, "they", 0)   // "you" before a verb
MFO_STR(Pk_RwYouObj, "them", 0)   // "you" anywhere else
MFO_STR(Pk_RwYouNonVerb, "to|from|with|for|in|on|at|by|of|and|than|as|if|when|while|against|near|around|into|over|under", 0)   // words after which "you" is NOT followed by a verb; separated by |
