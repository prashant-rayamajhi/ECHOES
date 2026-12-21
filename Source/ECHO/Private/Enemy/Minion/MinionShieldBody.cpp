#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Enemy/Minion/TerraShieldBody.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

namespace
{
	//盾が横へ振れた時、盾の面に沿って間隔を戻せる角度。
	constexpr float faceLimit = .6f;

	//走りや踏み込みで詰まる前に、少し先の位置で間合いを取る。
	constexpr float approachLead = .09f;
}

//移動と盾の骨の更新が終わるまで待つ。
UTerraShieldBody::UTerraShieldBody()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

//盾の位置が確定したら、プレイヤーとの間に空間を作る。
void UTerraShieldBody::TickComponent(float _delta, ELevelTick _tick, FActorComponentTickFunction* _function)
{
	Super::TickComponent(_delta, _tick, _function);
	if (auto* enemy = Cast<AMinionEnemyCharacter>(GetOwner())) { enemy->UpdateShieldBody(_delta); }
}

//盾役のBPで有効にした場合だけ、間合いの更新を始める。
void AMinionEnemyCharacter::SetupShieldBody()
{
	if (!m_keepShieldDistance || !HasAuthority() || !m_shield->GetStaticMesh()) { return; }
	m_shieldBody->AddTickPrerequisiteComponent(GetMesh());
	m_shieldBody->SetComponentTickEnabled(true);
}

//プレイヤーの近くへ進む時、盾の縁を含めた間合いを取る。
float AMinionEnemyCharacter::GetShieldStopDist(const AActor& _target) const
{
	if (!m_keepShieldDistance || !GetGuardShield()) { return 0.f; }
	const auto* capsule = _target.FindComponentByClass<UCapsuleComponent>();
	if (!capsule) { return 0.f; }

	const FVector toward = (_target.GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	const FBoxSphereBounds& shield = m_shield->Bounds;
	const float edge = FVector::DotProduct(toward.GetAbs(), shield.BoxExtent);
	const float front = FVector::DotProduct(shield.Origin - GetActorLocation(), toward);
	return front + edge + capsule->GetScaledCapsuleRadius() + m_shieldGap;
}

//構えで盾が動いて体に当たったら、盾役が間隔を戻す。
void AMinionEnemyCharacter::UpdateShieldBody(float _delta)
{
	if (!IsCombatActive() || IsHidden() || !GetGuardShield()) { return; }

	auto* move = GetCharacterMovement();
	const FBox bounds = m_shield->GetStaticMesh()->GetBoundingBox();
	FTransform shield = m_shield->GetComponentTransform();
	const FVector box = bounds.GetExtent() * shield.GetScale3D().GetAbs();
	shield.SetLocation(shield.TransformPosition(bounds.GetCenter()));

	for (auto it = GetWorld()->GetPlayerControllerIterator(); it; ++it)
	{
		const auto* controller = it->Get();
		const auto* player = controller ? Cast<ACharacter>(controller->GetPawn()) : nullptr;
		if (!player || !player->GetCapsuleComponent()->IsQueryCollisionEnabled()) { continue; }

		//盾に近い高さで、プレイヤーの体の中心線と盾の最短距離を調べる。
		const auto* capsule = player->GetCapsuleComponent();
		const float radius = capsule->GetScaledCapsuleRadius();
		const float stem = capsule->GetScaledCapsuleHalfHeight() - radius;
		const FVector center = capsule->GetComponentLocation();
		const float height = FMath::Clamp(shield.GetLocation().Z, center.Z - stem, center.Z + stem);
		const FVector axisPoint(center.X, center.Y, height);
		const FVector velocity = player->GetVelocity();
		const FVector lead(velocity.X * approachLead, velocity.Y * approachLead, 0.);
		const FVector next = axisPoint + lead;
		const FVector local = shield.InverseTransformPositionNoScale(axisPoint);
		const FVector surface = local.BoundToBox(-box, box);
		const FVector future = shield.InverseTransformPositionNoScale(next);
		const FVector futureSurface = future.BoundToBox(-box, box);
		const float distance = FMath::Min(FVector::Dist(local, surface), FVector::Dist(future, futureSurface));
		if (distance >= radius + m_shieldGap) { continue; }

		//プレイヤーを押さず、壁に当たったら壁沿いにずれる。
		FVector away = (GetActorLocation() - center).GetSafeNormal2D();
		if (away.IsNearlyZero()) { away = -GetActorForwardVector(); }
		const FVector separation = shield.TransformVectorNoScale(surface - local);
		const FVector face = separation.GetSafeNormal2D();
		if (FVector::DotProduct(face, away) > faceLimit) { away = face; }

		//間に挟まれた時も、盾をプレイヤーに向けて押し込まない。
		const FVector axis = shield.InverseTransformVectorNoScale(away).GetAbs();
		const float edge = FVector::DotProduct(axis, box);
		const float front = FVector::DotProduct(shield.GetLocation() - axisPoint, away);
		const float overlap = FMath::Max(0.f, radius + edge - front);
		const float speed = m_shieldSpaceSpeed * _delta;
		const float closing = FMath::Max(0.f, FVector::DotProduct(lead, away));
		const float step = FMath::Min(overlap + m_shieldGap + closing, FMath::Max(speed, overlap));
		const FVector offset = away * step;
		FHitResult hit;
		move->SafeMoveUpdatedComponent(offset, GetActorQuat(), true, hit);
		shield.SetLocation(m_shield->GetComponentTransform().TransformPosition(bounds.GetCenter()));
		if (!hit.IsValidBlockingHit()) { continue; }
		const FVector remain = offset * (1.f - hit.Time);
		FVector side = FVector::VectorPlaneProject(remain, hit.Normal).GetSafeNormal2D();
		if (side.IsNearlyZero())
		{
			//真後ろが壁なら、プレイヤーがいる側と逆へ少しずれる。
			side = FVector::CrossProduct(FVector::UpVector, hit.Normal).GetSafeNormal2D();
			const FVector towardPlayer = center - shield.GetLocation();
			if (FVector::DotProduct(side, towardPlayer) > 0.f) { side = -side; }
		}
		const float slide = FMath::Min(remain.Size2D(), speed);
		FHitResult wall;
		move->SafeMoveUpdatedComponent(side * slide, GetActorQuat(), true, wall);
		if (wall.IsValidBlockingHit() && wall.Time <= UE_SMALL_NUMBER)
		{
			move->SafeMoveUpdatedComponent(-side * slide, GetActorQuat(), true, wall);
		}
		shield.SetLocation(m_shield->GetComponentTransform().TransformPosition(bounds.GetCenter()));
	}
}
