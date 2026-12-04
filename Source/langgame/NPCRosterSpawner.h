#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NPCRosterSpawner.generated.h"

class ACharacter_NPC;

/**
 * Spawns the demo island's cast of NPCs around itself when play starts. Place one in the level.
 *
 * The cast (20 people, written in NPCRosterSpawner.cpp):
 *   - 5 English speakers who always speak English (helpers; "Always Speak This Language" is ticked).
 *   - 15 others from Irish (6), French (3), German (3) and Spanish (3) backgrounds. Their names, jobs and speech
 *     habits come from that background, but like every other NPC they speak the language the player is learning.
 *
 * Who they are (name, age, job, background) is fixed. How they behave (temperament, formality, language
 * difficulty, mood, how much they like the player, wandering, giving quests) is rolled from Seed, so the same
 * Seed always gives the same cast; change it to reroll. Language difficulty is weighted towards easy levels.
 *
 * Each NPC is spawned with a fixed actor name (NPC_<Name>), which is its NPC ID, so saved conversations,
 * dispositions and quests find the same person next session. An NPC whose name already exists in the level
 * is skipped. Positions are random points on the navmesh within SpawnRadius (or around the spawner without one).
 */
UCLASS()
class LANGGAME_API ANPCRosterSpawner : public AActor
{
	GENERATED_BODY()

public:
	ANPCRosterSpawner();

	/** The NPC class to spawn (BP_Character_NPC, for its mesh). */
	UPROPERTY(EditAnywhere, Category = "Roster")
	TSubclassOf<ACharacter_NPC> NPCClass;

	/** Rolls the behaviour of the cast. Same seed, same cast. */
	UPROPERTY(EditAnywhere, Category = "Roster")
	int32 Seed = 2026;

	/** NPCs are placed at random navmesh points within this distance of the spawner (cm). */
	UPROPERTY(EditAnywhere, Category = "Roster", meta = (ClampMin = "200"))
	float SpawnRadius = 2500.f;

	/** Minimum distance between two spawned NPCs (cm). */
	UPROPERTY(EditAnywhere, Category = "Roster", meta = (ClampMin = "0"))
	float MinSpacing = 250.f;

	/** Off: spawn nothing (keeps the actor in the level without the cast, e.g. for testing placed NPCs). */
	UPROPERTY(EditAnywhere, Category = "Roster")
	bool bSpawnOnBeginPlay = true;

	/** Seconds to wait for the navmesh to be ready around the spawner before giving up and warning. */
	UPROPERTY(EditAnywhere, Category = "Roster", meta = (ClampMin = "0"))
	float MaxNavmeshWait = 60.f;

protected:
	virtual void BeginPlay() override;

private:
	/**
	 * Spawns the cast once there is navmesh to stand on. At level start the navmesh may not be there yet (it can be
	 * rebuilt on load), so this retries on a timer.
	 */
	void TrySpawnRoster();
	/** True once random points around the spawner can be found (or there's no navigation system to wait for). */
	bool IsNavmeshReady() const;
	void SpawnRoster();

	FTimerHandle SpawnTimer;
	float WaitedForNavmesh = 0.f;
	bool FindSpawnPoint(FRandomStream& Stream, const TArray<FVector>& Taken, FVector& OutPoint) const;
};
