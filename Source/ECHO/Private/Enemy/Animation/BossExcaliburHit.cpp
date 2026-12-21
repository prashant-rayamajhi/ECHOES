#include "Enemy/Animation/BossExcaliburHit.h"
#include "Combat/EBDefenseFeedback.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "Enemy/Combat/EnemyHitEffect.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Player/CombatComponent.h"

//実際に届く相手を調べ、壁越しや床から離れた相手への命中を避ける。
void UBossExcaliburHit::Notify(USkeletalMeshComponent* _mesh, UAnimSequenceBase* _anim,
	const FAnimNotifyEventReference& _event)
{
	Super::Notify(_mesh, _anim, _event);
	auto* boss = _mesh ? Cast<AEnemyCharacterBase>(_mesh->GetOwner()) : nullptr;
	if (!boss || _mesh != boss->GetMesh() || !boss->HasAuthority() || !boss->IsActing()) { return; }
	const auto* action = boss->GetActiveAction();
	if (!action) { return; }

	const FVector origin = boss->GetActorLocation();
	const float floor = origin.Z - boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float edge = FMath::Cos(FMath::DegreesToRadians(m_bladeAngle));
	const FCollisionObjectQueryParams worldGeometry(ECC_WorldStatic);
	for (TActorIterator<ACharacter> it(boss->GetWorld()); it; ++it)
	{
		ACharacter* target = *it;
		if (!boss->m_targeting->IsCandidate(target)) { continue; }
		const FVector center = target->GetActorLocation();
		const FVector offset = center - origin;
		const float distance = offset.Size2D();
		if (distance > FMath::Max(m_bladeRange, m_waveRange)) { continue; }

		const FVector direction = offset.GetSafeNormal2D();
		const bool inFront = direction.IsNearlyZero() || FVector::DotProduct(boss->GetActorForwardVector(), direction) >= edge;
		const bool blade = distance <= m_bladeRange && inFront && FMath::Abs(offset.Z) <= m_bladeHeight;
		const float feet = center.Z - target->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const bool grounded = target->GetCharacterMovement()->IsMovingOnGround();
		const bool wave = distance <= m_waveRange && grounded && FMath::Abs(feet - floor) <= m_waveHeight;
		if (!blade && !wave) { continue; }

		const FCollisionQueryParams query(SCENE_QUERY_STAT(Excalibur), false, boss);
		FHitResult wall;
		if (boss->GetWorld()->LineTraceSingleByObjectType(wall, origin, center, worldGeometry, query)) { continue; }
		const auto* combat = target->FindComponentByClass<UCombatComponent>();
		if (combat && combat->IsDodging())
		{
			boss->ApplyPerfectDodge(target);
			continue;
		}

		//重なった場合も一度に渡し、被弾直後の無敵で片方が失われないようにする。
		const float scale = (blade ? 1.f : 0.f) + (wave ? m_waveDamage : 0.f);
		const float damage = action->m_damage * scale;
		const auto type = UEBHeavyUnblockableDamageType::StaticClass();
		if (UGameplayStatics::ApplyDamage(target, damage, boss->GetController(), boss, type) <= 0.f) { continue; }
		if (target == boss->m_combatTarget) { boss->RecordAttackHit(); }
		if (boss->m_hitFx) { boss->m_hitFx->ShowStrike(center, -direction); }
	}
}
