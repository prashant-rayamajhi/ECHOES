#include "Enemy/Boss/BossShadowSummon.h"
#include "Enemy/Boss/BossShadow.h"
#include "Enemy/Boss/BossPosture.h"
#include "Enemy/Boss/BossSpacing.h"
#include "Enemy/Boss/BossApproach.h"
#include "Enemy/Combat/Combat.h"
#include "Enemy/Core/EnemyTraversal.h"
#include "Enemy/Combat/Defense.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"

namespace
{
	//追跡中に、この距離を進めたら足止め時間を数え直す。
	constexpr float stuckTravel = 30.f;

	//交代後に二人の体が重ならないための距離。
	constexpr float swapGap = 125.f;

	//足が床に埋まらないための余白。
	constexpr float floorGap = 3.f;

	//候補の近くから歩ける床を探す幅。
	constexpr float floorSearch = 60.f;

	//元の場所に戻れない時に試す方向の数と間隔。
	constexpr int32 returnDirections = 8;
	constexpr float returnAngleStep = 360.f / returnDirections;

	//交代の前に移動指示と実際の速度を止める。
	void StopWalk(ACharacter& _who)
	{
		if(auto* ai = Cast<AAIController>(_who.GetController())) { ai->StopMovement(); }
		_who.GetCharacterMovement()->StopMovementImmediately();
	}

	//着地点から相手まで歩いて戻れるか調べる。
	bool HasPath(ABossEnemyCharacter& _boss, const FVector& _place, const FVector& _target)
	{
		const auto* path = UNavigationSystemV1::FindPathToLocationSynchronously(&_boss, _place, _target, &_boss);
		return path && path->IsValid() && !path->IsPartial();
	}

	//攻撃、抜刀、退避、段差移動を途中で止めない。
	bool CanStartStep(ABossEnemyCharacter& _boss)
	{
		if(!_boss.IsCombatActive() || _boss.IsActing()) { return false; }
		if(!_boss.m_approach->HasDrawn() || _boss.m_approach->IsDrawing()) { return false; }
		if(_boss.m_spacing->IsSpacing() || _boss.m_defense->IsBusy()) { return false; }
		if(_boss.m_traversal->IsTraversing()) { return false; }

		return _boss.GetCharacterMovement()->IsMovingOnGround();
	}

	//見失った相手を探している時も追跡として扱う。
	bool IsChasing(ABossEnemyCharacter& _boss, AActor* _target)
	{
		auto* ai = Cast<AAIController>(_boss.GetController());
		if(!ai) { return false; }
		if(ai->GetMoveStatus() == EPathFollowingStatus::Moving) { return true; }

		const FVector acceleration = _boss.GetCharacterMovement()->GetCurrentAcceleration();
		if(acceleration.SizeSquared2D() > 1.f) { return true; }

		return _boss.CanDecide() && !ai->LineOfSightTo(_target);
	}

	//両方が移れた時だけ交代を成立させる。
	bool SwapPlaces(ABossEnemyCharacter& _boss, ABossShadow& _shadow, const FVector& _arrival, const FVector& _returnSpot)
	{
		const FVector old = _shadow.GetActorLocation();
		const auto teleport = ETeleportType::TeleportPhysics;
		StopWalk(_boss);
		StopWalk(_shadow);
		if(!_shadow.SetActorLocation(_returnSpot, false, nullptr, teleport)) { return false; }
		if(_boss.SetActorLocation(_arrival, false, nullptr, teleport)) { return true; }

		//本体が移れなかった場合は影だけ元に戻す。
		_shadow.SetActorLocation(old, false, nullptr, teleport);
		return false;
	}

	//交代後も自分の攻撃相手を向く。
	void FaceTarget(AActor& _who, const AActor* _target)
	{
		if(!IsValid(_target)) { return; }

		const FVector direction = _target->GetActorLocation() - _who.GetActorLocation();
		_who.SetActorRotation(direction.GetSafeNormal2D().Rotation());
	}
}

//突進で追う前に、走って離れる相手には瞬間移動を試す。
bool UBossShadowSummon::TryChaseBlink(ABossEnemyCharacter& _boss, AActor& _target)
{
	if(!m_enableBlink || _boss.m_bossPhase != EBossPhase::PhaseTwo) { return false; }
	if(!CanStartStep(_boss) || IsChanging()) { return false; }

	//相手がこちらから離れる速さを調べる。
	const FVector toward = (_target.GetActorLocation() - _boss.GetActorLocation()).GetSafeNormal2D();
	const float awaySpeed = FVector::DotProduct(_target.GetVelocity(), toward);
	if(awaySpeed < m_blinkChaseSpeed) { return false; }

	return TryBlink(_boss, _target, false, GetWorld()->GetTimeSeconds());
}

//近距離への接近と退避は、姿を消す前に移動先を確かめる。
bool UBossShadowSummon::TryBlink(ABossEnemyCharacter& _boss, AActor& _target, bool _retreat, double _now)
{
	m_blinkState = TEXT("Unavailable");
	if(!m_enableBlink || _boss.m_bossPhase != EBossPhase::PhaseTwo) { return false; }
	if(_now < m_nextSwap || !_boss.GetPendingComboId().IsNone() || IsWaitingForSwap(&_boss)) { return false; }

	//相手が見えている戦闘中にだけ使う。
	const auto* ai = Cast<AAIController>(_boss.GetController());
	m_blinkState = TEXT("TargetHidden");
	if(!ai || !ai->LineOfSightTo(&_target)) { return false; }

	const FVector from = _boss.GetActorLocation();
	const FVector target = _target.GetActorLocation();
	const float distance = FVector::Dist2D(from, target);
	m_blinkState = TEXT("OutsideRange");
	if(!_retreat && (distance < m_blinkRange.X || distance > m_blinkRange.Y)) { return false; }

	//接近では手前の横へ出る。退避では向きを大きく変えずに後ろへ離れる。
	const FVector away = (from - target).GetSafeNormal2D();
	if(away.IsNearlyZero()) { return false; }

	const float reach = _boss.GetMeleeDistance();
	const FVector anchor = _retreat ? from : target;
	const float step = _retreat ? m_blinkRetreat : reach;
	const auto* capsule = _boss.GetCapsuleComponent();
	FCollisionQueryParams query(SCENE_QUERY_STAT(BossBlink), false, &_boss);
	const FName profile = capsule->GetCollisionProfileName();
	const float radius = capsule->GetScaledCapsuleRadius();
	const float height = capsule->GetScaledCapsuleHalfHeight() - floorGap;
	const auto shape = FCollisionShape::MakeCapsule(radius, FMath::Max(height, radius));

	m_blinkState = TEXT("NoLanding");
	for (const float angle : m_escapeAngles)
	{
		if(FMath::Abs(angle) > returnAngleStep) { continue; }
		const FVector direction = away.RotateAngleAxis(angle, FVector::UpVector);
		FVector dest;
		if(!FindLanding(_boss, anchor + direction * step, floorSearch, nullptr, dest)) { continue; }

		//急な段差や、壁・家具を横切る場所は使わない。
		const float heightChange = FMath::Abs(dest.Z - from.Z);
		if(heightChange > _boss.GetCharacterMovement()->MaxStepHeight) { continue; }
		const float gap = FVector::Dist2D(dest, target);
		if(_retreat && gap < distance + m_retreatGain) { continue; }
		if(!_retreat && gap > reach + floorSearch) { continue; }
		if(!HasPath(_boss, dest, target)) { continue; }
		m_blinkState = TEXT("PathBlocked");
		if(GetWorld()->SweepTestByProfile(from, dest, FQuat::Identity, profile, shape, query)) { continue; }

		//移動できた時だけ、出発点と到着点の両方に煙を出す。
		StopWalk(_boss);
		if(!_boss.SetActorLocation(dest, false, nullptr, ETeleportType::TeleportPhysics)) { continue; }
		FaceTarget(_boss, &_target);
		if(m_blinkSmoke && GetNetMode() != NM_DedicatedServer)
		{
			const FVector feet = FVector::UpVector * capsule->GetScaledCapsuleHalfHeight();
			const FVector scale(m_blinkScale);
			const FRotator rotation = _boss.GetActorRotation();
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_blinkSmoke, from - feet, rotation, scale);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_blinkSmoke, dest - feet, rotation, scale);
		}
		PlayArrival(_boss);
		if(_retreat) { m_restEnd = _now + m_restTime; }
		m_nextSwap = _now + m_swapDelay;
		m_blockedSince = 0.;
		m_spawnState = _retreat ? TEXT("BlinkRetreat") : TEXT("BlinkApproach");
		m_blinkState = m_spawnState;
		return true;
	}
	return false;
}

//歩ける床を探し、その上にキャラクターの体が入るか調べる。
bool UBossShadowSummon::FindLanding(const ACharacter& _body, const FVector& _near, float _width, const AActor* _other, FVector& _spot) const
{
	auto* world = GetWorld();
	auto* nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(world);
	if(!nav) { return false; }

	//キャラの背の高さに合わせて歩ける床を探す。
	const auto* capsule = _body.GetCapsuleComponent();
	const float height = capsule->GetScaledCapsuleHalfHeight();
	const FVector extent(_width, _width, height + _width);
	FNavLocation floor;
	if(!nav->ProjectPointToNavigation(_near, floor, extent)) { return false; }

	//本体と影を除いて、実際の床の傾きを調べる。
	FCollisionQueryParams query(SCENE_QUERY_STAT(ShadowLanding), false, &_body);
	query.AddIgnoredActor(_other);
	const FVector up = FVector::UpVector * height;
	const FVector start = floor.Location + up;
	const FVector end = floor.Location - up;
	FHitResult hit;
	if(!world->LineTraceSingleByChannel(hit, start, end, ECC_WorldStatic, query)) { return false; }
	if(!_body.GetCharacterMovement()->IsWalkable(hit)) { return false; }

	//壁や他の敵に体が重ならない場所だけを使う。
	_spot = hit.ImpactPoint + FVector::UpVector * (height + floorGap);
	const auto shape = capsule->GetCollisionShape();
	const auto profile = capsule->GetCollisionProfileName();
	return !world->OverlapBlockingTestByProfile(_spot, FQuat::Identity, profile, shape, query);
}

//本体がいた場所に影を置けない時は、周りの八方向を試す。
bool UBossShadowSummon::FindReturn(ABossEnemyCharacter& _boss, ABossShadow& _shadow, const FVector& _arrival, FVector& _spot) const
{
	const FVector from = _boss.GetActorLocation();
	if(FindLanding(_shadow, from, floorSearch, &_boss, _spot)) { return FVector::Dist2D(_arrival, _spot) >= swapGap; }

	//場所の周りを45度ずつ回り、離れて立てる床を探す。
	for (int32 i = 0; i < returnDirections; ++i)
	{
		const float angle = i * returnAngleStep;
		const FVector dir = FVector::ForwardVector.RotateAngleAxis(angle, FVector::UpVector);
		const FVector near = from + dir * swapGap;
		if(!FindLanding(_shadow, near, floorSearch, &_boss, _spot)) { continue; }
		if(FVector::Dist2D(_arrival, _spot) > swapGap) { return true; }
	}
	return false;
}

//煙の中で踏み込み、相手を向いたまま構え直す。
void UBossShadowSummon::PlayArrival(ABossEnemyCharacter& _boss)
{
	auto* anim = _boss.GetMesh()->GetAnimInstance();
	if(!anim || !m_swapMove) { return; }

	const auto result = EMontagePlayReturnType::MontageLength;
	if(anim->Montage_Play(m_swapMove, 1.f, result, m_swapStart) > 0.f) { m_changeMove = m_swapMove; }
}

//交代の動作中か、安全な距離で休んでいるか調べる。
bool UBossShadowSummon::IsChanging() const
{
	const auto* boss = Cast<ABossEnemyCharacter>(GetOwner());
	if(!boss) { return false; }
	if(m_changeMove.IsValid() && boss->GetCurrentMontage() == m_changeMove.Get()) { return true; }
	if(GetWorld()->GetTimeSeconds() >= m_restEnd) { return false; }

	const auto* target = boss->m_combatTarget.Get();
	return IsValid(target) && boss->GetDistanceTo(target) > boss->GetMeleeDistance();
}

//交代する二人だけ、影の出現を待つ。
bool UBossShadowSummon::IsWaitingForSwap(const AActor* _who) const
{
	if(!m_reserveShade.IsValid() || GetWorld()->GetTimeSeconds() >= m_rescueEnd) { return false; }

	return _who == GetOwner() || _who == m_reserveShade.Get();
}

//本体の攻撃に続けて、影の剣が同じ相手に届くか調べる。
bool UBossShadowSummon::CanCover(const ABossShadow& _partner) const
{
	const auto* boss = Cast<ABossEnemyCharacter>(GetOwner());
	if(!boss || !boss->IsActing()) { return false; }
	if(GetWorld()->GetTimeSeconds() < m_nextSwap) { return false; }

	//本体に次の一撃があり、二人が同じ相手を狙っている時だけ連携する。
	const auto* target = boss->m_combatTarget.Get();
	if(!target || target != _partner.m_combatTarget) { return false; }

	const auto* move = boss->GetActiveAction();
	if(!move || move->m_damage <= 0.f) { return false; }
	if(move->m_hitNextId.IsNone() && move->m_hitChoices.IsEmpty()) { return false; }
	if(_partner.GetDistanceTo(target) > boss->GetMeleeDistance()) { return false; }

	return _partner.GetDistanceTo(boss) >= swapGap;
}

//攻撃後に影の追撃や位置の交代を予約する。
void UBossShadowSummon::PlanAfterAttack()
{
	auto* boss = Cast<ABossEnemyCharacter>(GetOwner());
	if(!boss || !boss->HasAuthority()) { return; }

	const double now = GetWorld()->GetTimeSeconds();

	//影がいる時だけ連携を予約し、体勢を戻す判断は影がいなくても行う。
	if(m_shadow.IsValid() && !boss->GetPendingComboId().IsNone())
	{
		m_relayEnd = now + FMath::Max(PrimaryComponentTick.TickInterval, m_relayWindow);
	}
	TryStep(*boss, now);
}

//安全な影の位置と、本体が立っていた位置を一度に交換する。
bool UBossShadowSummon::TryStep(ABossEnemyCharacter& _boss, double _now)
{
	m_blinkState = TEXT("Busy");
	auto* target = _boss.m_combatTarget.Get();
	if(!IsValid(target) || IsChanging() || !CanStartStep(_boss))
	{
		m_blockedSince = 0.;
		return false;
	}

	//追跡中に進めなかった時間を数える。
	const FVector from = _boss.GetActorLocation();
	const FVector targetPos = target->GetActorLocation();
	const float distance = FVector::Dist2D(from, targetPos);
	const bool chasing = distance > m_drawRange && IsChasing(_boss, target);
	if(!chasing || FVector::Dist2D(from, m_lastPlace) > stuckTravel || m_blockedSince == 0.)
	{
		m_lastPlace = from;
		m_blockedSince = chasing ? _now : 0.;
	}

	//足止め、退避、追撃のどれが必要か調べる。
	const bool rescue = m_reserveShade.IsValid() && _now < m_rescueEnd;
	const bool chaseBlocked = chasing && _now - m_blockedSince >= m_stuckTime;
	const bool stuck = chaseBlocked || (rescue && !m_rescuePanic);
	const bool lowPosture = _boss.m_posture->m_enabled && _boss.m_posture->GetRatio() <= m_lowPosture;
	const bool lowHP = _boss.GetHealth() <= _boss.GetMaxHealth() * m_panicHP;
	const bool attacking = _boss.m_defense->IsTargetAttacking(target);
	const bool threatened = lowHP && attacking;
	const bool needsRest = lowPosture || threatened || (rescue && m_rescuePanic);
	const bool panic = distance < m_drawRange && needsRest;
	const bool relay = m_relayEnd > _now && !_boss.GetPendingComboId().IsNone();
	m_blinkState = TEXT("Cooldown");
	if(_now < m_nextSwap) { return false; }

	m_blinkState = TEXT("NeedsAttackBreak");

	//追跡が止まった時は、歩ける位置へ出られるか試す。
	if(!panic && !relay && !rescue && chaseBlocked && _boss.CanDecide())
	{
		if(TryBlink(_boss, *target, false, _now)) { return true; }
	}
	if(!stuck && !panic && !relay) { return false; }

	//切迫していない時は、空いている床へバックステップする。
	const bool safeRetreat = panic && !stuck && !relay && !rescue && !attacking;
	if(safeRetreat && _boss.CanDecide())
	{
		if(!m_safeRetreat.IsNone() && _boss.RequestAction(m_safeRetreat))
		{
			m_nextSwap = _now + m_swapDelay;
			m_blockedSince = 0.;
			m_blinkState = TEXT("StepRetreat");
			return true;
		}
	}

	//追撃では届く影を、退避では間合いを広げられる影を探す。
	const bool followOnly = relay && !panic && !stuck;
	const float retreatDistance = FMath::Max(distance + m_retreatGain, m_spawnRange);
	ABossShadow* partner = nullptr;
	FVector arrival, returnSpot;
	float bestFit = -TNumericLimits<float>::Max();
	for (auto* shadow : { m_shadow.Get(), m_secondShadow.Get() })
	{
		if(!IsValid(shadow) || !shadow->IsCombatActive() || shadow->IsActing()) { continue; }
		if(!shadow->GetCharacterMovement()->IsMovingOnGround()) { continue; }

		//退避用の影も、姿が現れる前には交換しない。
		const bool needsRelay = relay || IsWaitingForSwap(shadow);
		if(needsRelay && !shadow->CanRelay()) { continue; }
		if(!needsRelay && shadow->IsRepositioning()) { continue; }
		if(followOnly && shadow->m_combatTarget != target) { continue; }

		//本体と影の両方に立つ場所があり、相手まで戻れる影だけを選ぶ。
		FVector nextPlace, nextReturn;
		if(!FindLanding(_boss, shadow->GetActorLocation(), floorSearch, shadow, nextPlace)) { continue; }
		if(!FindReturn(_boss, *shadow, nextPlace, nextReturn)) { continue; }
		const float next = FVector::Dist2D(nextPlace, targetPos);
		if(panic && !stuck && next < retreatDistance) { continue; }

		//壁の向こうには交代しない。
		FCollisionQueryParams sight(SCENE_QUERY_STAT(ShadowSight), false, shadow);
		sight.AddIgnoredActor(target);
		sight.AddIgnoredActor(&_boss);
		if(GetWorld()->LineTraceTestByChannel(nextPlace, targetPos, ECC_Visibility, sight)) { continue; }
		if(followOnly && next > _boss.GetMeleeDistance()) { continue; }
		if(!HasPath(_boss, nextPlace, targetPos)) { continue; }

		//危険なら遠い影を、連携なら相手に近い影を選ぶ。
		if(stuck && !panic && next >= distance) { continue; }
		const float fit = panic ? next : -FMath::Abs(next - _boss.GetMeleeDistance());
		if(fit <= bestFit) { continue; }
		bestFit = fit;
		partner = shadow;
		arrival = nextPlace;
		returnSpot = nextReturn;
	}
	if(!partner)
	{
		if(panic && !stuck && !rescue && TryBlink(_boss, *target, true, _now)) { return true; }
		if(!stuck && !panic) { return false; }
		if(rescue || m_secondShadow.IsValid()) { return false; }
		if(!m_shadowClass || _now < m_nextTime) { return false; }

		return SpawnEscapeShadow(_boss, *target, panic, stuck, _now);
	}

	//両者の移動が成功した後にだけ、BPで選んだ煙と動作を再生する。
	if(!SwapPlaces(_boss, *partner, arrival, returnSpot)) { return false; }

	FaceTarget(_boss, target);
	FaceTarget(*partner, partner->m_combatTarget.Get());
	partner->PlaySmoke();
	partner->PlaySmokeAt(arrival);
	PlayArrival(_boss);
	if(panic) { m_restEnd = _now + m_restTime; }
	m_nextSwap = _now + FMath::Max(1.f, m_swapDelay);
	m_reserveShade.Reset();

	//予約を使い切り、同じ相手を狙っていれば影に追撃を任せる。
	m_rescueEnd = 0.;
	m_relayEnd = 0.;
	m_blockedSince = 0.;
	const bool follow = (relay || panic) && partner->m_combatTarget == target;
	if(follow && partner->GetDistanceTo(target) <= partner->GetMeleeDistance()) { partner->RelayStrike(m_relayAction); }
	m_spawnState = TEXT("Swapping");
	return true;
}

//見通せる床を比べ、攻める時は挟み込める位置、退く時は離れた位置を選ぶ。
ABossShadow* UBossShadowSummon::SpawnShade(ABossEnemyCharacter& _boss, AActor& _target, bool _escape, bool _retreat, bool _join)
{
	const auto* shade = m_shadowClass->GetDefaultObject<ABossShadow>();
	const FVector from = _boss.GetActorLocation();
	const FVector target = _target.GetActorLocation();
	const FVector forward = (target - from).GetSafeNormal2D();
	const float reach = _boss.GetMeleeDistance();
	const float distance = FVector::Dist2D(from, target);
	const float safeRange = FMath::Max(distance + m_retreatGain, m_spawnRange);
	const auto& angles = _escape ? m_escapeAngles : m_spawnAngles;
	const auto* capsule = shade->GetCapsuleComponent();
	const float radius = capsule->GetScaledCapsuleRadius();
	const float height = capsule->GetScaledCapsuleHalfHeight();

	//長椅子や柱のすぐ横は避ける。床からの高さは変えない。
	const auto room = FCollisionShape::MakeCapsule(radius + floorGap, height);
	FCollisionQueryParams query(SCENE_QUERY_STAT(ShadeRoom), false, &_boss);
	query.AddIgnoredActor(&_target);
	TArray<TPair<float, FVector>> spots;
	for (float angle : angles)
	{
		//攻める時は相手の周囲、退避時は本体の周囲を調べる。
		if(_retreat) { angle += m_escapeTurn; }
		const FVector direction = forward.RotateAngleAxis(angle, FVector::UpVector);
		const FVector anchor = distance > m_spawnRange ? from + forward * m_spawnRange : target;
		const FVector near = _retreat ? from + direction * m_spawnRange : anchor + direction * reach;


		FVector spot;
		if(!FindLanding(*shade, near, floorSearch, nullptr, spot)) { continue; }
		if(FVector::Dist2D(from, spot) < swapGap) { continue; }
		const float gap = FVector::Dist2D(spot, target);
		if(_retreat && gap < safeRange) { continue; }
		if(gap < swapGap) { continue; }

		//実際の出現時と同じ向きで、体が入るかを確かめる。
		const FRotator facing = (target - spot).GetSafeNormal2D().Rotation();
		if(GetWorld()->OverlapBlockingTestByChannel(spot, FQuat::Identity, ECC_Pawn, room)) { continue; }
		if(GetWorld()->EncroachingBlockingGeometry(shade, spot, facing)) { continue; }
		if(GetWorld()->LineTraceTestByChannel(spot, target, ECC_Visibility, query)) { continue; }

		//正面に重ならず横から届く場所を優先する。
		const float side = FMath::Abs(FVector::CrossProduct(forward, direction).Z);
		const float score = _retreat ? gap : reach * side - FMath::Abs(gap - reach);
		spots.Emplace(score, spot);
	}

	//通路が途切れていたり、直前に誰かが入ったりしたら次の候補へ移る。
	spots.Sort([](const auto& a, const auto& b) { return a.Key > b.Key; });
	for (const auto& candidate : spots)
	{
		const FVector spot = candidate.Value;
		if(!HasPath(_boss, spot, target)) { continue; }
		const FRotator facing = (target - spot).GetSafeNormal2D().Rotation();
		const FTransform pose(facing, spot);
		const auto collision = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
		auto* actor = GetWorld()->SpawnActorDeferred<ABossShadow>(m_shadowClass, pose, &_boss, nullptr, collision);
		if(!actor) { continue; }

		//BPの大きさを二重に掛けないよう、最初と同じ座標と回転を渡す。
		const float life = FMath::Max(1.f, m_lifeMin);
		actor->m_summoner = &_boss;
		actor->Setup(&_target, _escape ? life : FMath::FRandRange(life, FMath::Max(life, m_lifeMax)));
		if(_join) { actor->StartJoin(m_joinAction, m_joinDelay, m_range); }
		UGameplayStatics::FinishSpawningActor(actor, pose);
		if(IsValid(actor)) { return actor; }
	}
	return nullptr;
}

//影だけが出現を待ち、本体は攻撃と防御を続ける。
bool UBossShadowSummon::SpawnEscapeShadow(ABossEnemyCharacter& _boss, AActor& _target, bool _panic, bool _stuck, double _now)
{
	auto* shade = SpawnShade(_boss, _target, true, _panic && !_stuck, false);
	if(!shade)
	{
		m_nextSwap = _now + 1.;
		return false;
	}

	//次に動作が切れた時に、交代できるかもう一度調べる。
	if(m_shadow.IsValid()) { m_secondShadow = shade; }
	else { m_shadow = shade; }
	m_reserveShade = shade;
	m_rescuePanic = _panic && !_stuck;
	m_rescueEnd = _now + shade->m_showDelay + shade->m_riseTime + m_relayWindow;
	m_nextTime = _now + m_cooldown;
	m_spawnState = TEXT("WaitingForSwap");
	return true;
}
