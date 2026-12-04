/*
 * NPCNameGenerator: an NPC's name made from its gender and the language it speaks, instead of a prewritten one.
 *
 *   English  "Adjective Name", alliterating where a word fits: "Jolly Josh", "Cheery Clara".
 *   Irish    "Name Adjective", the adjective following the name as an epithet. After a woman's name it is lenited
 *            (séimhiú: Máire Mhór, Síle Chiúin, Nóra Fhial); after a man's name it is not (Seán Mór, Cian Ciúin).
 *            Vowels, l, n, r and sc/sm/sp/st don't lenite (Áine Óg, Orla Rua, Bríd Stuama).
 *
 * The first name always matches the gender, so "he" / "she" in quests and reports can never disagree with the name.
 * Other languages return an empty name (the caller falls back to NamesByLanguage / BaseName).
 */
#pragma once

#include "CoreMinimal.h"
#include "LanguageTypes.h"

struct FGeneratedNPCName
{
	FString Full;      // "Seán Mór"
	FString FirstName; // "Seán": a real name, not vocabulary
};

namespace NPCNameGenerator
{
	/** Seed decides the pick (the same seed always gives the same name). Attempt > 0 gives another name for the same seed (to avoid duplicates). */
	FGeneratedNPCName Make(ELearningLanguage Language, bool bMale, uint32 Seed, int32 Attempt = 0);

	/** Irish lenition of one word: "mór" -> "mhór", "ciúin" -> "chiúin"; unchanged where Irish doesn't lenite. */
	FString Lenite(const FString& Word);
}
