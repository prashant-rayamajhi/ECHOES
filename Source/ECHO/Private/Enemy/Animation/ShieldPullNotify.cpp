#include "Enemy/Animation/ShieldPullNotify.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Components/SkeletalMeshComponent.h"

//他の敵と装備用のメッシュからの通知は使わない。
void UShieldPullNotify::Notify(USkeletalMeshComponent* _mesh, UAnimSequenceBase* _animation,
	const FAnimNotifyEventReference& _reference)
{
	Super::Notify(_mesh, _animation, _reference);
	auto* minion = _mesh ? Cast<AMinionEnemyCharacter>(_mesh->GetOwner()) : nullptr;
	if (minion && _mesh == minion->GetMesh()) { minion->ReleaseShieldPull(); }
}
