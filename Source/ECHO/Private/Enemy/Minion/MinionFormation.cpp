#include "Enemy/Minion/MinionFormation.h"
#include "Enemy/Minion/MinionCombatDirector.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "Enemy/Combat/Defense.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"

//判定に使う幅や待ち時間。
namespace MinionFormationTuning
{
	//周回速度の下限。
	constexpr auto minOrbitSpeed = 50.f;
	//移動先を更新する間隔。
	constexpr auto moveDelay = .45;
	//一度に周回する角度の上限。
	constexpr auto maxOrbitStep = 25.f;
	//周回の基本速度。
	constexpr auto ringSpeed = 180.f;
	//歩ける場所を探す横幅。
	constexpr auto navWidth = 100;
	//歩ける場所を探す高さ。
	constexpr auto navHeight = 250;
	//移動を止める距離。
	constexpr auto stopRange = 35.f;
	//更新間隔の下限。
	constexpr auto minUpdateDelay = .2f;
	//移動先を求めるための時間幅。
	constexpr auto moveStep = .7f;
	//移動先の補正に使う余裕。
	constexpr auto pathMargin = .7f;
}

//初期設定と必要な部品を用意する。
UMinionFormation::UMinionFormation()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = MinionFormationTuning::minUpdateDelay;
}

//この部品を持つ敵を返す。
AEnemyCharacterBase* UMinionFormation::Enemy() const
{
	return Cast<AEnemyCharacterBase>(GetOwner());
}

//ゲーム開始時に必要な状態を準備する。
void UMinionFormation::BeginPlay()
{
	Super::BeginPlay();

	//敵の役割決めはサーバー側で行う。
	if (GetOwner()->HasAuthority())
	{
		GetWorld()->GetSubsystem<UMinionCombatDirector>()->Register(this);
	}
}

//終了時にタイマーや登録を解除する。
void UMinionFormation::EndPlay(const EEndPlayReason::Type _reason)
{
	SetOrbit(false);
	if (auto* director = GetWorld()->GetSubsystem<UMinionCombatDirector>())
	{
		director->Unregister(this);
	}
	Super::EndPlay(_reason);
}

//攻撃する役目を終えて待機へ戻る。
void UMinionFormation::ReleaseTurn()
{
	//処理の対象となる敵。
	auto* enemy = Enemy();
	if (m_holdDuel && !m_counterTurn && m_hasTurn && enemy && enemy->IsCombatActive() && m_target.IsValid() && enemy->m_combatTarget == m_target.Get())
	{
		return;
	}
	GiveUpTurn();
}

//現在の担当を外し、次の一手まで間を置く。
void UMinionFormation::GiveUpTurn()
{
	//役目を終えた相手に、次の攻撃までの間を作る。
	if (m_hasTurn)
	{
		GetWorld()->GetSubsystem<UMinionCombatDirector>()->ClearPlayerGuard(this);
		GetWorld()->GetSubsystem<UMinionCombatDirector>()->PauseTarget(m_target.Get(), m_groupRest);
	}
	m_counterTurn = false;
	m_hasTurn = false;
	m_gapSince = -1.;
	m_ready = GetWorld()->GetTimeSeconds() + FMath::Max(0.f, m_restTime);
	if (IsProvoked()) m_ready = FMath::Min(m_ready, m_counterReady);
}

//攻撃してきた相手への反撃を予約する。
void UMinionFormation::Provoke(AActor* _attacker)
{
	//処理の対象となる敵。
	auto* enemy = Enemy();
	if (!enemy || !enemy->HasAuthority() || !enemy->IsCombatActive() || !IsValid(_attacker) ||
		_attacker == enemy)
	{
		return;
	}

	//タンク分身が狙いに残っている間は、別の分身へ反撃しない。
	if (enemy->m_targeting->GetTauntTarget()) { return; }

	m_counterTarget = _attacker;

	//攻撃の途中で別の相手へ急に向かないようにする。
	if (!enemy->IsActing() || enemy->m_combatTarget == _attacker)
	{
		if (enemy->m_combatTarget != _attacker) { GiveUpTurn(); }
		enemy->m_combatTarget = _attacker;
	}

	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();
	if (m_counterUntil <= now)
	{
		m_counterReady =
			now + FMath::Max(MinionFormationTuning::minUpdateDelay, m_counterDelay);
	}
	m_counterUntil = now + FMath::Max(1.f, m_counterTime);
	m_ready = FMath::Min(m_ready, m_counterReady);
}

//反撃を開始する時間か調べる。
bool UMinionFormation::WantsCounter() const
{
	const auto* enemy = Enemy();
	if (!enemy || !m_counterTarget.IsValid() || enemy->m_combatTarget != m_counterTarget.Get()) { return false; }

	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();
	return now >= m_counterReady && now < m_counterUntil;
}

//攻撃してきた相手への反撃待ちか調べる。
bool UMinionFormation::IsProvoked() const
{
	return GetWorld()->GetTimeSeconds() < m_counterUntil;
}

//相手を向いた周回移動を切り替える。
void UMinionFormation::SetOrbit(bool _enabled)
{
	//処理の対象となる敵。
	auto* enemy = Enemy();
	if (!enemy) { return; }

	//移動を管理する部品。
	auto* move = enemy->GetCharacterMovement();
	auto* ai = Cast<AAIController>(enemy->GetController());
	if (_enabled && !m_orbit)
	{
		m_oldOrient = move->bOrientRotationToMovement;
		m_oldDesired = move->bUseControllerDesiredRotation;
		m_oldYaw = enemy->bUseControllerRotationYaw;
		m_oldSpeed = move->MaxWalkSpeed;
		move->bOrientRotationToMovement = false;
		move->bUseControllerDesiredRotation = true;
		enemy->bUseControllerRotationYaw = false;
		move->MaxWalkSpeed = FMath::Max(MinionFormationTuning::minOrbitSpeed, m_orbitSpeed);
	}
	else if (!_enabled && m_orbit)
	{
		move->bOrientRotationToMovement = m_oldOrient;
		move->bUseControllerDesiredRotation = m_oldDesired;
		enemy->bUseControllerRotationYaw = m_oldYaw;
		move->MaxWalkSpeed = m_oldSpeed;
		//盾役の注視はBTで管理し、攻撃やガードへ移っても維持する。
		const auto* minion = Cast<AMinionEnemyCharacter>(enemy);
		const bool keepFocus = minion && minion->m_role == EMinionRole::Shield;
		if (!keepFocus && ai && ai->GetFocusActor() == m_target.Get())
			ai->ClearFocus(EAIFocusPriority::Gameplay);
	}
	m_orbit = _enabled;
	if (!_enabled) { m_reservedPoint.Reset(); }
	if (_enabled && ai) { ai->SetFocus(m_target.Get()); }
}

//経過時間に合わせて敵の状態を更新する。
void UMinionFormation::TickComponent(float _delta, ELevelTick _type, FActorComponentTickFunction* _fn)
{
	Super::TickComponent(_delta, _type, _fn);

	//処理の対象となる敵。
	auto* enemy = Enemy();
	if (!enemy || !enemy->HasAuthority()) { return; }
	if (!m_enabled)
	{
		SetOrbit(false);
		return;
	}
	if (m_target.Get() != enemy->m_combatTarget)
	{
		SetOrbit(false);
		m_counterTurn = false;
		m_hasTurn = false;
		m_gapSince = -1.;
		m_target = enemy->m_combatTarget;
		m_ringGoal = FVector::ZeroVector;
		m_nextMove = 0.;
		const double now = GetWorld()->GetTimeSeconds();
		const bool counter = IsProvoked() && m_counterTarget == m_target;
		m_ready = counter ? FMath::Max(now, m_counterReady) : now + FMath::Max(0.f, m_observeTime);
	}

	GetWorld()->GetSubsystem<UMinionCombatDirector>()->Update();

	//敵の行動を操作するAI。
	auto* ai = Cast<AAIController>(enemy->GetController());
	if (!ai || !enemy->IsCombatActive() || !m_target.IsValid())
	{
		SetOrbit(false);
		return;
	}
	//登場モンタージュ中は、陣形へ移動させない。
	const auto* minion = Cast<AMinionEnemyCharacter>(enemy);
	const bool showing = minion && minion->m_spawnMontage && enemy->GetCurrentMontage() == minion->m_spawnMontage;
	const bool pushed = minion && minion->IsComboFinishing();
	if (showing || pushed || m_hasTurn || enemy->IsActing() || enemy->m_defense->IsBusy())
	{
		SetOrbit(false);
		return;
	}
	SetOrbit(true);

	//盾役は周回から外し、味方の前か自分の間合いを保つ。
	if (minion && minion->m_role == EMinionRole::Shield)
	{
		MoveShield(*ai, *enemy);
		return;
	}

	//近すぎる時は相手を向いたまま素早く離れる。
	const bool retreat = FVector::Dist2D(enemy->GetActorLocation(), m_target->GetActorLocation()) < m_radius - MinionFormationTuning::stopRange;
	enemy->GetCharacterMovement()->MaxWalkSpeed = FMath::Max(MinionFormationTuning::minOrbitSpeed, retreat ? m_retreatSpeed : m_orbitSpeed);
	if (enemy->m_defense->ShouldStartGuard())
	{
		SetOrbit(false);
		if (enemy->RequestAction()) { return; }
		SetOrbit(true);
	}
	if (enemy->m_stationary || !enemy->GetCharacterMovement()->IsMovingOnGround()) { return; }
	if (m_ringGoal.IsNearlyZero()) { return; }

	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();
	if (now < m_nextMove) { return; }
	m_nextMove = now + MinionFormationTuning::moveDelay;

	//相手を囲む中心位置。
	const FVector center = m_target->GetActorLocation();

	//中心から外へ向かう方向。
	const FVector radial = enemy->GetActorLocation() - center;

	//方向を決める角度。
	const float angle = FMath::RadiansToDegrees(FMath::Atan2(radial.Y, radial.X));

	//目的地へ向かう方向。
	const FVector goalDir = m_ringGoal - center;

	//移動したい位置。
	const float desired = FMath::RadiansToDegrees(FMath::Atan2(goalDir.Y, goalDir.X));

	//遠い持ち場へ一度に回り込まず、今回進める角度を制限する。
	const float difference = FMath::FindDeltaAngleDegrees(angle, desired);
	const float stepLimit = MinionFormationTuning::maxOrbitStep;
	const float step = angle + FMath::Clamp(difference, -stepLimit, stepLimit);

	//判定に使う半径。
	const float goalRadius = goalDir.Size2D();
	const float radius = FMath::FInterpConstantTo(radial.Size2D(), goalRadius, MinionFormationTuning::moveStep, m_retreatSpeed);

	//経路上の次の位置。
	const FVector waypoint = center + FRotator(0, step, 0).Vector() * radius;
	m_reservedPoint.Reset();
	if (MoveToOrbitPoint(*ai, *enemy, waypoint)) { return; }

	//壁際で持ち場が重なった時は、一つ外側に場所があるか調べる。
	const FVector outward = (waypoint - center).GetSafeNormal2D();
	const FVector outerPoint = waypoint + outward * m_slotSpacing;
	if (!MoveToOrbitPoint(*ai, *enemy, outerPoint)) { ai->StopMovement(); }
}

//行き先の間隔と経路を確かめてから周回する。
bool UMinionFormation::MoveToOrbitPoint(AAIController& _ai, AEnemyCharacterBase& _enemy, const FVector& _goal)
{
	//目的地の周りで床を探す範囲。
	const auto* nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation projected;
	const float width = MinionFormationTuning::navWidth;
	const FVector searchArea(width, width, MinionFormationTuning::navHeight);
	if (!nav || !nav->ProjectPointToNavigation(_goal, projected, searchArea)) { return false; }
	const auto* director = GetWorld()->GetSubsystem<UMinionCombatDirector>();
	if (!director || !director->IsOrbitPointClear(*this, projected.Location)) { return false; }

	//目的地までの移動経路。
	auto* path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), _enemy.GetActorLocation(), projected.Location, &_enemy);
	if (!path || !path->IsValid() || path->IsPartial()) { return false; }
	//相手の近くからでも、外へ離れる経路なら通れる。
	const FVector center = m_target->GetActorLocation();
	const float safeRange = _enemy.GetMeleeDistance() * MinionFormationTuning::pathMargin;
	for (int32 i = 1; i < path->PathPoints.Num(); ++i)
	{
		const FVector from = (path->PathPoints[i - 1] - center) * FVector(1, 1, 0);
		const FVector to = (path->PathPoints[i] - center) * FVector(1, 1, 0);
		if (from.Size2D() < safeRange && FVector::DotProduct(from, to - from) >= 0.f) { continue; }
		if (FMath::PointDistToSegment(FVector::ZeroVector, from, to) < safeRange) { return false; }
	}
	const float stop = MinionFormationTuning::stopRange;
	const auto result = _ai.MoveToLocation(projected.Location, stop, false, true, true, true, nullptr, false);
	if (result == EPathFollowingRequestResult::Failed) { return false; }
	m_reservedPoint = projected.Location;
	return true;
}

//盾役は相手から離れるための移動をせず、味方がいれば攻撃線に入る。
void UMinionFormation::MoveShield(AAIController& _ai, AEnemyCharacterBase& _enemy)
{
	auto* move = _enemy.GetCharacterMovement();
	if (_enemy.m_stationary || !move->IsMovingOnGround()) { return; }
	move->MaxWalkSpeed = m_coverSpeed;

	//構えが必要なら移動より優先する。
	if (_enemy.m_defense->ShouldStartGuard())
	{
		SetOrbit(false);
		if (_enemy.RequestAction()) { return; }
		SetOrbit(true);
	}

	//進路を毎フレーム取り直さない。
	const double now = GetWorld()->GetTimeSeconds();
	if (now < m_nextMove) { return; }
	m_nextMove = now + MinionFormationTuning::moveDelay;

	const FVector start = _enemy.GetActorLocation();
	const FVector threat = m_target->GetActorLocation();
	const float stop = MinionFormationTuning::stopRange;
	const float reach = _enemy.GetMeleeDistance();
	const auto* shield = Cast<AMinionEnemyCharacter>(&_enemy);
	const float shieldDist = shield ? shield->GetShieldStopDist(*m_target) : 0.f;
	auto* director = GetWorld()->GetSubsystem<UMinionCombatDirector>();
	if (!director) { return; }
	const auto* ally = director->FindCoverAlly(_enemy, m_target.Get(), m_coverRange);
	if (ally)
	{
		//二人の間に立てるだけの幅がある時に、味方の前へ入る。
		const FVector line = ally->GetActorLocation() - threat;
		const float gap = line.Size2D();
		const float body = _enemy.GetCapsuleComponent()->GetScaledCapsuleRadius();
		const float allyBody = ally->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const float lead = FMath::Max(m_coverLead, body + allyBody);
		const float minimum = FMath::Max(body, shieldDist);
		if (gap > lead + minimum)
		{
			const float offset = FMath::Clamp(gap - lead, minimum, FMath::Max(minimum, reach));
			FVector goal = threat + line.GetSafeNormal2D() * offset;
			goal.Z = ally->GetNavAgentLocation().Z;
			if (MoveToOrbitPoint(_ai, _enemy, goal)) { return; }
		}
	}

	//同じ場所に盾役がいれば、自分の方向から間合いを取る。
	const FVector radial = m_ringGoal.IsNearlyZero() ? start - threat : m_ringGoal - threat;
	const float stand = FMath::Max3(stop, reach - stop, shieldDist);
	const FVector flank = threat + radial.GetSafeNormal2D() * stand;
	if (MoveToOrbitPoint(_ai, _enemy, flank)) { return; }

	//内側が詰まっていれば外側で構える。
	if (!m_ringGoal.IsNearlyZero() && MoveToOrbitPoint(_ai, _enemy, m_ringGoal)) { return; }
	m_reservedPoint.Reset();
	_ai.StopMovement();
}
