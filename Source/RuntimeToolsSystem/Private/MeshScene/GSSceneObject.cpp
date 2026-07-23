#include "MeshScene/GSSceneObject.h"
#include <atomic>

#include "GameFramework/Actor.h"

namespace local {
	static std::atomic<int> ObjectIDGenerator = 1;
}

UGSSceneObject::UGSSceneObject()
{
	ObjectID = local::ObjectIDGenerator++;
}

const AActor* UGSSceneObject::GetConstActor() const
{
	return const_cast<UGSSceneObject*>(this)->GetActor();
}

void UGSSceneObject::SetTransform(FTransform Transform)
{
	GetActor()->SetActorTransform(Transform);
}

FTransform UGSSceneObject::GetTransform() const
{
	return GetConstActor()->GetActorTransform();
}

void UGSSceneObject::ResetSceneObjectIDGenerator()
{
	local::ObjectIDGenerator = 1;
}

void UGSSceneObject::SetVisible(bool bVisible)
{
	GetActor()->SetActorHiddenInGame(!bVisible);
}

bool UGSSceneObject::IsVisible() const
{
	// Mirror SetVisible(), which toggles the actor's hidden-in-game flag. The root component's own
	// visibility flag is left untouched by SetActorHiddenInGame, so reading it here would always
	// report visible — read the actor hidden state instead so the two stay consistent.
	if (const AActor* Actor = GetConstActor())
		return !Actor->IsHidden();
	return true;
}