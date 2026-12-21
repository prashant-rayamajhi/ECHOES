#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Enemy/Animation/EnemyDeathFade.h"
#include "AIController.h"
#include "Engine/World.h"
#include "Enemy/Core/EnemyData.h"
#include "Animation/AnimMontage.h"
#include "Enemy/Minion/MinionFormation.h"
#include "Enemy/Minion/MinionCombatDirector.h"
#include "Enemy/Minion/MinionParryResponse.h"
#include "Enemy/Minion/TerraShieldBody.h"
#include "Components/SphereComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Enemy/Combat/Combat.h"
#include "Enemy/Combat/Defense.h"
#include "Enemy/Combat/EnemyHitEffect.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "EngineUtils.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"

//判定に使う幅や待ち時間。
namespace MinionEnemyCharacterTuning
{
	//待ち時間の下限。
	constexpr auto minWait = .1f;

	//地上の被弾で、よろめきを止めるまでの短い時間。
	constexpr float pushTime = .24f;
}

//初期設定と必要な部品を用意する。
AMinionEnemyCharacter::AMinionEnemyCharacter()
{
	//盾の判定は攻撃線で調べる。味方や移動を遮る衝突は付けない。
	m_shield = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RoleShield"));
	m_shield->SetupAttachment(GetMesh());
	m_shield->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	//盾の骨が動いた後に、盾役の間合いを更新する。
	m_shieldBody = CreateDefaultSubobject<UTerraShieldBody>(TEXT("ShieldBody"));

	//不要な敵では無効のまま。PrimeのBPだけで有効にする。
	m_leftHand = CreateDefaultSubobject<USphereComponent>(TEXT("LeftHandHit"));
	m_rightHand = CreateDefaultSubobject<USphereComponent>(TEXT("RightHandHit"));
	for (auto* hand : { m_leftHand.Get(), m_rightHand.Get() })
	{
		hand->SetupAttachment(GetMesh());
		hand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		hand->SetCollisionResponseToAllChannels(ECR_Ignore);
		hand->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		hand->SetGenerateOverlapEvents(false);
	}
	m_formation = CreateDefaultSubobject<UMinionFormation>(TEXT("Formation"));
	m_parry = CreateDefaultSubobject<UMinionParryResponse>(TEXT("ParryResponse"));
}

//手の骨が未設定なら、体の中心に余計な判定を出さない。
void AMinionEnemyCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (m_role == EMinionRole::Shield && GetMesh()->DoesSocketExist(m_shieldSocket))
	{
		m_shield->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, m_shieldSocket);

		//盾と重なる左の武器だけを隠す。
		if (!m_hiddenShieldWeapon.IsNone())
		{
			GetMesh()->HideBoneByName(m_hiddenShieldWeapon, PBO_None);
		}
		SetupShieldBody();
	}
	m_leftHand->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, m_leftBone);
	m_rightHand->AttachToComponent(GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, m_rightBone);
	for (auto* hand : { m_leftHand.Get(), m_rightHand.Get() })
	{
		const bool enabled = m_handHits && !hand->GetAttachSocketName().IsNone() && GetMesh()->DoesSocketExist(hand->GetAttachSocketName());
		hand->SetCollisionEnabled(enabled ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}

	//登場動作が終わってから、次の攻撃を選ぶ。
	if (m_spawnMontage)
	{
		const float duration = PlayAnimMontage(m_spawnMontage);
		m_readyTime = FMath::Max(m_readyTime, GetWorld()->GetTimeSeconds() + duration);
	}
}

//立ち止まっている盾役も、移動と同じ速さで相手へ向き直る。
void AMinionEnemyCharacter::Tick(float _delta)
{
	Super::Tick(_delta);
	UpdateComboPush(_delta);
	if (m_role != EMinionRole::Shield || !HasAuthority() || !IsCombatActive()) { return; }
	UpdateShield();
	if (!IsValid(m_combatTarget) || GetCurrentMontage() || IsActing() || m_defense->IsBusy()) { return; }

	//移動中の旋回は移動コンポーネントに任せる。
	const auto* move = GetCharacterMovement();
	if (!move->IsMovingOnGround() || !move->Velocity.IsNearlyZero()) { return; }
	FVector direction = m_combatTarget->GetActorLocation() - GetActorLocation();
	direction.Z = 0.;
	if (direction.IsNearlyZero()) { return; }
	const FRotator facing = direction.Rotation();
	SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), facing, _delta, move->RotationRate.Yaw));
}

//盾役で、専用の構えが設定されているか。
bool AMinionEnemyCharacter::UsesShieldStance() const
{
	return m_role == EMinionRole::Shield && m_shieldStance;
}

//構えや解除の途中は、別の行動へ切り替えない。
bool AMinionEnemyCharacter::IsShieldBusy() const
{
	if (!UsesShieldStance()) { return false; }
	if (GetCurrentMontage() == m_shieldStance) { return true; }
	const auto* world = GetWorld();
	return world && world->GetTimeSeconds() < m_shieldReleaseUntil;
}

//盾が体の前に出ている間だけ一撃を受け止める。
bool AMinionEnemyCharacter::IsShieldRaised() const
{
	if (!UsesShieldStance() || m_defense->m_bGuardBroken) { return false; }
	return GetCurrentMontage() == m_shieldStance && GetWorld()->GetTimeSeconds() >= m_shieldRaisedAt;
}

//相手が正面から攻撃を続けているか調べる。
bool AMinionEnemyCharacter::IsShieldThreat() const
{
	if (!UsesShieldStance() || !m_definition || !m_definition->m_useGuard) { return false; }
	if (!m_defense->IsFrontFacing(m_combatTarget) || !m_defense->IsThreat(m_combatTarget)) { return false; }
	return m_defense->IsTargetAttacking(m_combatTarget);
}

//連撃の短い間にも盾を保つ。
void AMinionEnemyCharacter::KeepShield()
{
	m_keepShieldUntil = GetWorld()->GetTimeSeconds() + m_shieldQuietTime;
}

//相手の攻撃が途切れるまで構えを保つ。
void AMinionEnemyCharacter::UpdateShield()
{
	if (!UsesShieldStance()) { return; }
	const bool holding = GetCurrentMontage() == m_shieldStance;
	if (!IsValid(m_combatTarget) || m_defense->m_bGuardBroken)
	{
		if (holding) { LowerShield(); }
		return;
	}

	const bool threat = IsShieldThreat();
	if (!holding)
	{
		if (threat) { RaiseShield(); }
		return;
	}
	if (threat) { KeepShield(); }
	if (GetWorld()->GetTimeSeconds() >= m_keepShieldUntil) { LowerShield(); }
}

//攻撃の途中を切らず、動ける時に盾を構える。
void AMinionEnemyCharacter::RaiseShield()
{
	if (!m_definition || !m_definition->m_useGuard) { return; }
	if (!CanDecide() || !GetCharacterMovement()->IsMovingOnGround() || GetCurrentMontage()) { return; }
	if (PlayAnimMontage(m_shieldStance) <= 0.f) { return; }
	if (auto* ai = Cast<AAIController>(GetController())) { ai->StopMovement(); }
	GetCharacterMovement()->StopMovementImmediately();
	m_shieldRaisedAt = GetWorld()->GetTimeSeconds() + m_shieldRaiseTime;
	KeepShield();
}

//攻撃に移る前に構えを滑らかに解除する。
void AMinionEnemyCharacter::LowerShield()
{
	StopAnimMontage(m_shieldStance);
	m_shieldReleaseUntil = GetWorld()->GetTimeSeconds() + m_shieldStance->BlendOut.GetBlendTime();
}

//盾が攻撃者と味方の間に入った時だけ守る。
bool AMinionEnemyCharacter::TryCover(AActor* _attacker, const AEnemyCharacterBase& _ally, bool _heavy)
{
	if (m_role != EMinionRole::Shield || !IsCombatActive() || m_defense->m_bGuardBroken) { return false; }
	const auto* shield = GetGuardShield();
	if (!shield || m_combatTarget != _attacker) { return false; }

	//正面からの攻撃線が、盾の横幅と上下の範囲に入るか調べる。
	const FVector start = _attacker->GetActorLocation();
	const FVector end = _ally.GetActorLocation();
	const FVector center = shield->Bounds.Origin;
	const FVector direction = (start - GetActorLocation()).GetSafeNormal2D();
	if (FVector::DotProduct(GetActorForwardVector(), direction) <= 0.f) { return false; }
	const FVector line = end - start;
	const double lengthSq = line.SizeSquared2D();
	if (lengthSq <= KINDA_SMALL_NUMBER) { return false; }
	const FVector flatOffset(center.X - start.X, center.Y - start.Y, 0.);
	const double fraction = FVector::DotProduct(flatOffset, line) / lengthSq;
	if (fraction <= 0. || fraction >= 1.) { return false; }
	FVector point = start + line * fraction;
	if (FVector::DistSquared2D(point, center) > FMath::Square(m_coverRadius)) { return false; }

	//攻撃位置が渡らない場合も、胴体の範囲で盾と重なる高さを調べる。
	const auto* capsule = _attacker->FindComponentByClass<UCapsuleComponent>();
	const float allyHeight = _ally.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float attackerHeight = capsule ? capsule->GetScaledCapsuleHalfHeight() : allyHeight;
	const double bodyHeight = FMath::Lerp(attackerHeight, allyHeight, float(fraction));
	const double shieldHeight = shield->Bounds.BoxExtent.Z;
	if (FMath::Abs(point.Z - center.Z) > shieldHeight + bodyHeight) { return false; }

	//盾の範囲内に受け止めた時の演出を出す。
	point.Z = FMath::Clamp(point.Z, center.Z - shieldHeight, center.Z + shieldHeight);
	const bool stance = UsesShieldStance();
	const bool guarding = stance ? IsShieldRaised() : m_combat->m_bGuarding;
	if (!guarding)
	{
		//今の一撃には間に合わない。構えが完成してから次の攻撃を受ける。
		if (stance) { RaiseShield(); }
		else if (!m_coverGuard.IsNone() && GetPendingComboId().IsNone()) { RequestAction(m_coverGuard); }
		return false;
	}
	if (stance) { KeepShield(); }

	//味方をかばった一撃も盾への命中として数える。
	const bool broken = stance ? m_defense->RecordShieldHit(_attacker, true) : m_defense->RecordHeavyHit(_attacker, _heavy);
	const auto reply = broken ? EDefenseResult::GuardBreak : EDefenseResult::Guard;
	m_defense->PublishResult(_attacker, reply);
	m_hitFx->PlayShield(*shield, point, start);
	return true;
}

//近くにいて、壁に遮られていない分身を探す。
TArray<AGhostCharacter*> AMinionEnemyCharacter::FindPullTargets() const
{
	TArray<AGhostCharacter*> targets;
	const auto* ai = Cast<AAIController>(GetController());
	if (!ai) { return targets; }

	const FVector origin = GetActorLocation();
	const FVector traceOffset(0.f, 0.f, m_pullTraceHeight);
	const FVector start = origin + traceOffset;
	const FCollisionObjectQueryParams walls(ECC_WorldStatic);
	const FCollisionQueryParams trace(SCENE_QUERY_STAT(ShieldPullWall), false, this);
	const FCollisionShape clearance = FCollisionShape::MakeSphere(m_pullClearance);
	for (TActorIterator<AGhostCharacter> it(GetWorld()); it; ++it)
	{
		auto* ghost = *it;
		if (!m_targeting->IsCandidate(ghost)) { continue; }
		const FVector offset = ghost->GetActorLocation() - origin;
		if (FMath::Abs(offset.Z) > m_pullHeight) { continue; }
		const float distance = offset.Size2D();
		if (distance <= m_pullStop || distance > m_pullRange) { continue; }
		const auto* move = ghost->GetCharacterMovement();
		if (!move || !move->IsMovingOnGround() || !ai->LineOfSightTo(ghost)) { continue; }

		//角から見えても、分身までの引き寄せ経路を壁が塞ぐ時は外す。
		const FVector end = ghost->GetActorLocation() + traceOffset;
		if (GetWorld()->SweepTestByObjectType(start, end, FQuat::Identity, walls, clearance, trace)) { continue; }
		targets.Add(ghost);
	}
	return targets;
}

//盾役はガードや連撃を止めず、分身が届く所にいる時だけ技を使う。
void AMinionEnemyCharacter::TryShieldPull()
{
	if (m_role != EMinionRole::Shield || m_pullAction.IsNone() || !CanDecide()) { return; }
	if (!GetPendingComboId().IsNone() || m_defense->ShouldStartGuard()) { return; }

	//離れた本体を追う担当は、間合いに入るまで引き寄せを待つ。
	auto* player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (m_targeting->KeepsPlayerTarget(player))
	{
		const float distance = FVector::Dist2D(GetActorLocation(), player->GetActorLocation());
		if (distance > GetMeleeDistance()) { return; }
	}

	if (!GetReadyAction(m_pullAction) || FindPullTargets().IsEmpty()) { return; }
	RequestAction(m_pullAction);
}

//盾を突き出したフレームで分身を引き寄せる。
void AMinionEnemyCharacter::ReleaseShieldPull()
{
	if (!HasAuthority() || !IsCombatActive() || m_role != EMinionRole::Shield) { return; }
	const auto* action = GetActiveAction();
	if (!action || action->m_actionId != m_pullAction || m_lastPull == m_actionSerial) { return; }
	m_lastPull = m_actionSerial;
	ShowShieldPull(m_shield->Bounds.Origin, GetActorRotation());

	const FVector origin = GetActorLocation();
	const float airTime = FMath::Max(MinionEnemyCharacterTuning::minWait, m_pullAirTime);
	for (auto* ghost : FindPullTargets())
	{
		const auto* move = ghost->GetCharacterMovement();
		const FVector offset = origin - ghost->GetActorLocation();
		const float travel = offset.Size2D() - m_pullStop;
		const float speed = FMath::Min(m_pullSpeed, travel / airTime);
		FVector launch = offset.GetSafeNormal2D() * speed;
		launch.Z = FMath::Abs(move->GetGravityZ()) * airTime * .5f;
		if (auto* ai = Cast<AAIController>(ghost->GetController())) { ai->StopMovement(); }
		ghost->LaunchCharacter(launch, true, true);
	}
}

//演出は盾役BPが選んだ素材を使う。
void AMinionEnemyCharacter::ShowShieldPull_Implementation(FVector _point, FRotator _direction)
{
	if (!m_pullEffect || GetNetMode() == NM_DedicatedServer) { return; }
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_pullEffect, _point, _direction, m_pullFxScale);
}

//実際にガードしている時の盾を返す。
const UStaticMeshComponent* AMinionEnemyCharacter::GetGuardShield() const
{
	const bool shield = m_role == EMinionRole::Shield && m_shield->GetStaticMesh() && m_shield->IsVisible();
	return shield ? m_shield.Get() : nullptr;
}

//ガード、受け流し、回避の結果が出てから次の手を変える。
float AMinionEnemyCharacter::GetActionWeightMultiplier(const FEnemyActionData& _action) const
{
	//盾で待った直後は、届く範囲の盾打ちを出しやすくする。
	const double now = GetWorld()->GetTimeSeconds();
	const bool justLowered = now >= m_shieldReleaseUntil && now - m_shieldReleaseUntil <= m_shieldCounterTime;
	if (UsesShieldStance() && m_shieldReleaseUntil > 0. && justLowered && _action.m_actionId == m_shieldAttack)
	{
		return m_shieldCounterWeight;
	}
	if (!HasDefenseRead()) { return 1.f; }
	const bool againstGuard = m_lastDefense == EDefenseResult::Guard && _action.m_kind == EEnemyAction::Heavy;
	const bool avoided = m_lastDefense == EDefenseResult::Parry || m_lastDefense == EDefenseResult::Deflect ||
		m_lastDefense == EDefenseResult::PerfectDodge;
	const bool againstEvade = avoided && _action.m_kind == EEnemyAction::Slash;
	return againstGuard || againstEvade ? m_readWeight : 1.f;
}

//通常攻撃を防がれた時だけ、ためのある攻撃も使いやすくする。
float AMinionEnemyCharacter::GetSpecialAttackChanceScale() const
{
	return HasDefenseRead() && m_lastDefense == EDefenseResult::Guard ? m_readWeight : 1.f;
}

//相手が変わったり時間が経ったりしたら、防御の記録を使わない。
bool AMinionEnemyCharacter::HasDefenseRead() const
{
	const bool sameTarget = m_lastDefender.IsValid() && m_lastDefender.Get() == m_combatTarget.Get();
	return sameTarget && GetWorld()->GetTimeSeconds() < m_readUntil;
}

//現在の状態で選べる攻撃か調べる。
bool AMinionEnemyCharacter::IsActionAllowed(const FEnemyActionData& _action) const
{
	//盾役は相手の連撃中に、構えを捨てて攻撃しない。
	if (UsesShieldStance() && (_action.m_kind == EEnemyAction::Guard || IsShieldThreat())) { return false; }
	if (!m_pullAction.IsNone() && _action.m_actionId == m_pullAction) { return m_role == EMinionRole::Shield; }
	if (_action.m_kind == EEnemyAction::Guard || _action.m_kind == EEnemyAction::Dodge) { return true; }
	if (!m_formation->HasTurn()) { return false; }
	if (IsActing() || !IsValid(m_combatTarget)) { return true; }
	const auto* director = GetWorld()->GetSubsystem<UMinionCombatDirector>();
	return director->HasAttackRoom(*m_formation, *m_combatTarget);
}

//攻撃終了後の次の行動を準備する。
void AMinionEnemyCharacter::OnAttackFinished()
{
	//今の攻撃で反撃相手を狙った時は、同じ予約で連続して攻めない。
	if (m_formation->GetCounterTarget() == m_combatTarget.Get()) { m_formation->ConsumeCounter(); }
	if (m_formation->m_rotateAfterAttack) { m_formation->GiveUpTurn(); }
	else { m_formation->ReleaseTurn(); }
}

//行動終了後の状態を整える。
void AMinionEnemyCharacter::OnActionEnded()
{
	Super::OnActionEnded();
	if (!m_actionSuccess && m_formation->HasTurn()) { m_formation->GiveUpTurn(); }
}

//攻撃を防がれた結果を受け取る。
void AMinionEnemyCharacter::AttackDefended_Implementation(AActor* _defender, EDefenseResult _result)
{
	//防御を見た相手に対してだけ、次の技を選ぶ材料にする。
	if (_result != EDefenseResult::PerfectDodge) { RememberDefense(_defender, _result); }
	if (_result == EDefenseResult::Parry)
	{
		m_parry->Begin(_defender);
		return;
	}
	Super::AttackDefended_Implementation(_defender, _result);
	if (!IsActing() && (_result == EDefenseResult::Parry || _result == EDefenseResult::Deflect))
	{
		m_formation->ReleaseTurn();
	}
}

//ジャスト回避の成立後に、相手を覚える。
void AMinionEnemyCharacter::OnPerfectDodge(AActor* _target)
{
	RememberDefense(_target, EDefenseResult::PerfectDodge);
}

//防御の結果を次の攻撃まで短く覚える。
void AMinionEnemyCharacter::RememberDefense(AActor* _defender, EDefenseResult _result)
{
	if (!HasAuthority() || !IsValid(_defender)) { return; }
	m_lastDefender = _defender;
	m_lastDefense = _result;
	m_readUntil = GetWorld()->GetTimeSeconds() + m_readTime;
}

//受け流された後の停止を解除する。
void AMinionEnemyCharacter::FinishParryReaction(UAnimMontage* _montage, float _duration)
{
	CancelAction();

	//対象の長さ。
	const float length = _montage ? PlayAnimMontage(_montage) : 0.f;
	m_readyTime = GetWorld()->GetTimeSeconds() + FMath::Max(FMath::Max(MinionEnemyCharacterTuning::minWait, _duration), length);
	m_formation->ReleaseTurn();
}

//最後の姿勢を保ってから消える。
float AMinionEnemyCharacter::GetDeathHold() const
{
	return FMath::Max(0.f, m_corpseTime - m_deathFade->m_duration);
}

//体力がなくなった時の処理を行う。
void AMinionEnemyCharacter::HandleHealthDepleted()
{
	if (UsesShieldStance() && GetCurrentMontage() == m_shieldStance) { LowerShield(); }
	m_leftHand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	m_rightHand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Super::HandleHealthDepleted();
	DetachFromControllerPendingDestroy();
}

//軽い斬撃は地上のまま押し、打ち上げ技は高さを保って横の距離だけ変える。
void AMinionEnemyCharacter::ReceiveComboPush(const AActor& _attacker, float _launchForce, bool _finishedCombo)
{
	if (!IsCombatActive()) { return; }
	if (IsComboFinishing() && !_finishedCombo && _launchForce <= 0.f) { return; }
	const FVector direction = (GetActorLocation() - _attacker.GetActorLocation()).GetSafeNormal2D();
	if (direction.IsNearlyZero()) { return; }
	if (_launchForce > 0.f && !GetCharacterMovement()->IsFlying())
	{
		constexpr float liftRate = .2f;
		m_comboPushLeft = 0.f;
		FVector velocity = direction * (_launchForce * m_comboLaunchScale);
		velocity.Z = _launchForce * liftRate;
		LaunchCharacter(velocity, true, true);
		return;
	}

	//ひるみ中も足元を保ち、当たった方向へ押す。
	if (m_comboPushSpeed <= 0.f) { return; }
	m_comboPushDirection = direction;
	m_comboFinishing = _finishedCombo;
	m_comboPushDuration = _finishedCombo ? m_comboFinishTime : MinionEnemyCharacterTuning::pushTime;
	m_comboPushLeft = m_comboPushDuration;

	//押し戻されている間は、AIが逆向きに走り出さないようにする。
	if (!_finishedCombo) { return; }
	CancelAction();
	if (auto* ai = Cast<AAIController>(GetController())) { ai->StopMovement(); }
	GetCharacterMovement()->StopMovementImmediately();
	m_readyTime = FMath::Max(m_readyTime, GetWorld()->GetTimeSeconds() + m_comboFinishTime);
}

//最初は強く押し、壁まで届いた場合はその場で止める。
void AMinionEnemyCharacter::UpdateComboPush(float _delta)
{
	if (m_comboPushLeft <= 0.f || !HasAuthority() || !IsCombatActive()) { return; }
	const float elapsed = FMath::Min(m_comboPushLeft, _delta);
	const float speed = (m_comboPushLeft - elapsed * .5f) / m_comboPushDuration;
	m_comboPushLeft -= elapsed;

	const float scale = m_comboFinishing ? m_comboFinishScale : 1.f;
	const FVector offset = m_comboPushDirection * (m_comboPushSpeed * scale * speed * elapsed);
	FHitResult hit;
	GetCharacterMovement()->SafeMoveUpdatedComponent(offset, GetActorQuat(), true, hit);
	if (hit.IsValidBlockingHit()) { m_comboPushLeft = 0.f; }
}

//ダメージを受けた後の反応を行う。
void AMinionEnemyCharacter::OnAcceptedHit(AActor* _attacker)
{
	Super::OnAcceptedHit(_attacker);

	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();
	if (!IsCombatActive() || !m_hitMontage || now < m_nextHit || (IsActing() && !m_interruptAttack))
	{
		return;
	}
	CancelAction();
	if (auto* ai = Cast<AAIController>(GetController())) { ai->StopMovement(); }
	GetCharacterMovement()->StopMovementImmediately();

	//対象の長さ。
	const float length = PlayAnimMontage(m_hitMontage);
	if (length > 0.f)
	{
		m_readyTime = now + length;
		m_nextHit = now + FMath::Max(length, m_hitCooldown);
	}
}

//ガードでも反撃を予約し、ひるみの再生とは分ける。
void AMinionEnemyCharacter::OnAttackReceived(AActor* _attacker)
{
	//本体担当は分身の攻撃を受けても、追跡中のプレイヤーを優先する。
	if (m_role == EMinionRole::PlayerHunter && m_combatTarget && m_combatTarget != _attacker) { return; }
	if (m_combatTarget && m_combatTarget != _attacker && m_targeting->KeepsPlayerTarget(m_combatTarget)) { return; }
	if (m_formation) { m_formation->Provoke(_attacker); }
}
