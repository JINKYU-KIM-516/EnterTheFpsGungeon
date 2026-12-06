#pragma once

#include "CoreMinimal.h"

class AActor;
class USceneComponent;
class UProceduralMeshComponent;

/**
 * Hand-built smooth meshes for the consumable pickups (generated once in code, no asset files).
 * Each model faces +X, is roughly 1 unit tall and is scaled by Size (world units).
 */
namespace FGModels
{
	UProceduralMeshComponent* Heart(AActor* Owner, USceneComponent* Parent, float Size);
	UProceduralMeshComponent* Shield(AActor* Owner, USceneComponent* Parent, float Size);
	UProceduralMeshComponent* BlankShell(AActor* Owner, USceneComponent* Parent, float Size);
	UProceduralMeshComponent* Key(AActor* Owner, USceneComponent* Parent, float Size);
	/** Rocket for the bazooka, nose along +X, about 1 unit long. */
	UProceduralMeshComponent* Rocket(AActor* Owner, USceneComponent* Parent, float Size);
	/** Ammo crate for the ammo box pickup. */
	UProceduralMeshComponent* AmmoBox(AActor* Owner, USceneComponent* Parent, float Size);
}
