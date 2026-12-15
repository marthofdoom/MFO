# Radiant AI for all NPCs: the end goal of Harbinger + IAUS (seed notes, 2026-12-15)

Source: coordinator session a935cdde (2026-12-15), marth's words verbatim. A starting point for a future design chat, not a design.

## marth's statements

- "For reference for you and any agent, the final stop for hartbinger and IAUS is a proper implementation of radiant AI bethesda originally envisioned. For ALL npcs. Using sims liek needs systems, and the existing morality/alignment. So it would be correct top view MFO as the pilot program where we push the limits of what real behaviour woudl look like"
- "Every step anything does for mfo should be asking is this how a real human would behave given the options the game allows. Now obviously the classes tint that. ... The goal of iaus is to create NPC actions that are so well informed(especially at high rapport), that it is mind blowing compared to modern analogues of NPC ai."
- "what teh game allows is a wide gamut in modern skyrim, espoecially with harbinger in play"
- On the outline below: "Thats mostly it. Our version would need to be able to prevent economic collapse and an NPCs poor decision from getting NPCs killed or breaking quests as well. SO for the full version, theres huge guard rails unless we can resolve it some other way, one easy one would be poverty class based UBI, so no character could ever truly run out of money. And working with skyrim economy overhauls woudl need to be assessed as well"

Standing rules derived: MFO CLAUDE.md principle 13 ("Would a real person do this?", "what the game allows is wide", the end goal).

## The outline marth said was "mostly it"

1. **Needs that change over time**: hunger, rest, safety, wealth, social contact, duty to job, faction or family. Urgency comes from how far a need is from comfortable, not from a fixed schedule.
2. **One utility brain (IAUS) over every verb the game allows**: eat, buy, steal, work, rest, flee, fight, help, hide, travel, talk, trade. Personality curves read from the actor shape the scoring.
3. **Morality as a real cost, not a filter**: weighed by his morality, how likely he is to be seen, and what he expects to happen if caught. Detection decides consequences.
4. **Perception and knowledge**: he acts only on what he has seen, heard or been told, never on what only the engine knows.
5. **Social layer**: relationships, grudges, gratitude, rumours spreading, helping friends, avoiding enemies. Rapport is MFO's pilot of this.
6. **Memory over time**: where food is, who cheated him, which shop pays best. Town restock from usage since the last restock is the first small instance.
7. **Doing things in the world through Harbinger**: compose per facet, never substitute a whole package. Quest packages and scenes keep priority.
8. **Detail that scales with distance**: loaded NPCs act fully; NPCs out of view run cheap simulation against real world state and catch up later. MFO's off-screen errand simulation is the pattern.
9. **Guardrails as first-class design**: the 2005 version failed on guardrails and performance, not on the idea.

## Guardrail pillars (marth's addition)

- **No economic collapse.**
  - A floor: poverty-class UBI, so no character can truly run out of money.
  - Real sources and sinks: wages, sales and the floor balanced against merchant gold refill, checked over simulated days.
  - Prices read from the engine's own settings (price settings, merchant gold, barter formulas), never hardcoded.
  - Economy overhauls detected at runtime and assessed one by one: defer to them, or read their result.
- **A bad decision must not get NPCs killed.**
  - The floor removes the motive.
  - Morality-as-cost makes reckless crime score low.
  - Consequences that don't kill: guards arrest, fine or chase off before they fight, shaped through Harbinger.
  - Witness and crowd checks.
  - Confidence keeps NPCs from picking fights they cannot win.
- **Never break quests.**
  - Quest packages, aliases, scenes and essential or protected actors outrank radiant choices (Harbinger priority).
  - Open gap: an NPC who matters to a quest that has not started yet. Proposed default: any actor referenced by an unfinished quest is protected from harm, theft and travel far from his post.

## What MFO already pilots

- IAUS = the brain. Harbinger = the hands. Rapport = the social layer.
- Town and loot = the economy and supply needs, including the crime pre-checks ("followers never commit detected crimes").
- The off-screen errand simulation = scaling detail with distance.
- Biggest missing piece for all NPCs: a general needs model (today only supplies, not hunger, sleep or social contact).

## Suggested first steps when this starts

1. A Fable design doc: pillars, guardrails, what exists vs what is missing, mapped to MFO and Harbinger code.
2. A Sonnet research survey of Skyrim economy overhauls: what each changes, and runtime detection.
3. Not verified yet: how much of points 3 to 6 Harbinger's existing claims could already carry.
