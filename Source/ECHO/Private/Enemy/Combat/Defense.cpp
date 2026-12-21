#include "Enemy/Combat/Defense.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "Enemy/Combat/Combat.h"
#include "Enemy/Boss/BossEnemyCharacter.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Combat/EBDefenseFeedback.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Player/CombatComponent.h"

//動作を確かめるための幅や待ち時間。
namespace DefenseTuning
{
	//一回転の角度。
	constexpr auto fullTurn = 360.0f;
	//判定時間の下限。
	constexpr auto minWindow = 0.05f;
	//姿勢を保つ時間の下限。
	constexpr auto minHold = 0.1f;
}

//初期設定と必要な部品を用意する。
UDefense::UDefense()
{
	PrimaryComponentTick.bCanEverTick = false;
}

//抽選の値が設定した確率に入るか調べる。
bool UDefense::PassesChance(float _roll, float _chance)
{
	return FMath::IsFinite(_roll) && FMath::IsFinite(_chance) && _roll >= 0 && _roll < FMath::Clamp(_chance, 0.0f, 1.0f);
}

//防御の反応中で次の行動を待つ必要があるか返す。
bool UDefense::IsBusy() const
{
	const auto* minion = Cast<AMinionEnemyCharacter>(GetOwner());
	if (minion && minion->IsShieldBusy()) { return true; }
	return m_bGuardBroken || (GetWorld() && GetWorld()->GetTimeSeconds() < m_guardPose) || (GetWorld() && GetWorld()->GetTimeSeconds() < m_busyUntilTime);
}

//相手が防御できる正面の範囲にいるか調べる。
bool UDefense::IsFrontFacing(AActor* _attacker) const
{
	//処理の対象となる敵。
	const AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->m_definition || !IsValid(_attacker) || _attacker == enemy)
	{
		return false;
	}

	//移動や判定に使う方向。
	const FVector direction = (_attacker->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D();
	if (direction.IsNearlyZero()) { return false; }

	//防御できる角度の半分。
	const float halfAngle = FMath::Clamp(enemy->m_definition->m_defenseFrontAngle, 0.0f, DefenseTuning::fullTurn) * .5f;
	return FVector::DotProduct(enemy->GetActorForwardVector().GetSafeNormal2D(), direction) >= FMath::Cos(FMath::DegreesToRadians(halfAngle));
}

//相手の向き、距離、間にある壁を確認する。
bool UDefense::IsThreat_Implementation(AActor* _target) const
{
	const auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->m_definition || !IsValid(_target)) { return false; }

	//相手から敵へ向かう方向。
	const FVector offset = enemy->GetActorLocation() - _target->GetActorLocation();
	if (offset.Size2D() > enemy->m_definition->m_guardRange || FMath::Abs(offset.Z) > m_threatHeight)
	{
		return false;
	}
	const float facing = FVector::DotProduct(_target->GetActorForwardVector().GetSafeNormal2D(), offset.GetSafeNormal2D());
	if (facing < FMath::Cos(FMath::DegreesToRadians(m_threatAngle))) { return false; }

	const auto* ai = Cast<AAIController>(enemy->GetController());
	return !ai || ai->LineOfSightTo(_target);
}

//相手の攻撃に備えてガードするか調べる。
bool UDefense::ShouldStartGuard() const
{
	//盾役の構えは、相手の連撃に合わせて盾役自身が管理する。
	const auto* minion = Cast<AMinionEnemyCharacter>(GetOwner());
	if (minion && minion->UsesShieldStance()) { return false; }

	//ガード後には、攻撃や退避を選ぶ時間を作る。
	if (GetWorld() && GetWorld()->GetTimeSeconds() < m_guardReady) { return false; }
	//処理の対象となる敵。
	const AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->m_definition || !enemy->m_definition->m_useGuard || IsBusy() || enemy->IsActing() || enemy->GetCharacterMovement()->IsFalling() || !IsFrontFacing(enemy->m_combatTarget))
	{
		return false;
	}

	return IsTargetAttacking(enemy->m_combatTarget) && IsThreat(enemy->m_combatTarget);
}

//相手が攻撃中か調べる。
bool UDefense::IsTargetAttacking_Implementation(AActor* _target) const
{
	if (!IsValid(_target)) { return false; }
	if (const UCombatComponent* combat = _target->FindComponentByClass<UCombatComponent>())
	{
		return combat->IsAttacking() && combat->IsPlayingAttackMontage();
	}

	//処理の対象となる敵。
	const AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());

	//対象のキャラクター。
	const ACharacter* character = Cast<ACharacter>(_target);

	//アニメーションを再生する部品。
	const UAnimInstance* anim = character && character->GetMesh() ? character->GetMesh()->GetAnimInstance() : nullptr;
	if (!enemy || !enemy->m_definition || !anim) { return false; }
	for (const auto& montage : enemy->m_definition->m_guardAttacks)
	{
		if (montage && anim->Montage_IsPlaying(montage)) { return true; }
	}
	return false;
}

//命中した攻撃を防げるか判断する。
EDefenseResult UDefense::ResolveHit(AActor* _attacker, bool _unblockable, bool _heavyAttack)
{
	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->HasAuthority() || !enemy->m_definition || _unblockable || !enemy->IsCombatActive() || m_bGuardBroken || GetWorld()->GetTimeSeconds() < m_busyUntilTime ||
		enemy->GetCharacterMovement()->IsFalling() || !IsFrontFacing(_attacker))
	{
		return EDefenseResult::None;
	}

	//BPから設定した敵のデータ。
	const UEnemyData* data = enemy->m_definition;

	//盾を振り直さず、構えたまま一撃ずつ受け止める。
	auto* minion = Cast<AMinionEnemyCharacter>(enemy);
	if (minion && minion->UsesShieldStance())
	{
		if (!minion->IsShieldRaised()) { return EDefenseResult::None; }
		minion->KeepShield();
		return EDefenseResult::Guard;
	}

	//影の盾を構えている間は受け止め、進行中の反撃モーションを切らない。
	const auto* boss = Cast<ABossEnemyCharacter>(enemy);
	if (boss && boss->m_tacticShield->IsVisible() && enemy->m_combat->m_bGuarding)
	{
		return EDefenseResult::Guard;
	}

	//通常ガードで防げる状態か。
	const double time = GetWorld()->GetTimeSeconds();
	const bool inWindow = m_guardLimit <= 0.f || time < m_guardEnd;
	const bool holding = time < m_guardPose;
	const bool guard = data->m_useGuard && ((inWindow && enemy->m_combat->m_bGuarding) || holding);

	//使用する行動の設定。
	const FEnemyActionData* action = enemy->GetActiveAction();

	//攻撃を中断せず防御できるか。
	const bool canReact = !enemy->IsActing() || (action && action->m_kind == EEnemyAction::Guard);

	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();

	//弾きの選ばれやすさ。
	const float deflectWeight = FMath::Max(0.0f, data->m_deflectWeight);

	//受け流しの選ばれやすさ。
	const float parryWeight = FMath::Max(0.0f, data->m_parryWeight);

	//選ばれやすさの合計。
	const float totalWeight = deflectWeight + parryWeight;

	//使える状態と間隔を確認してから、特殊防御を抽選する。
	if (data->m_useSpecialDefense && !_heavyAttack && canReact && now >= m_nextAttemptTime && totalWeight > 0.0f)
	{

		//連続で抽選し続けないよう、次の時刻を決める。
		m_nextAttemptTime = now + FMath::Max(DefenseTuning::minWindow, data->m_defenseInterval);

		//抽選した回数を記録する。
		++m_attempts;

		//抽選に使う確率。
		const float chance = enemy->GetSpecialDefenseChance();
		if (PassesChance(FMath::FRand(), chance))
		{
			++m_successes;

			//弾きを選んだか。
			const bool deflect = deflectWeight > 0 && (parryWeight <= 0 || FMath::FRand() < deflectWeight / totalWeight);

			//処理の結果。
			const EDefenseResult result = deflect ? EDefenseResult::Deflect : EDefenseResult::Parry;

			//持っている刀の数に合う防御の構えを選ぶ。
			UAnimMontage* move = deflect ? data->m_deflectMontage.Get() : data->m_parryMontage.Get();
			if (enemy->m_combat->HasTwoSwords())
			{

				//二刀用が設定されていれば、その構えに替える。
				UAnimMontage* dualMove = deflect ? data->m_dualDeflect.Get() : data->m_dualParry.Get();
				if (dualMove) { move = dualMove; }
			}

			//防御の動きと、その後の待ち時間を渡す。
			const float recovery = deflect ? data->m_deflectRecovery : data->m_parryRecovery;
			BeginReaction(move, recovery);

			m_counterUntil = m_busyUntilTime + data->m_counterTime;
			GetWorld()->GetTimerManager().SetTimer(m_counterTimer, this, &UDefense::TryCounter, DefenseTuning::minWindow, true);

			return result;
		}
	}

	if (guard && canReact)
	{
		//処理の結果。
		const EDefenseResult result = EDefenseResult::Guard;
		if (result == EDefenseResult::Guard)
		{
			RememberHit(_attacker);

			//受付時間を過ぎたら、今の受け止め動作だけを最後まで守る。
			if (!inWindow) { return result; }
			enemy->CancelAction();
			if (auto* ai = Cast<AAIController>(enemy->GetController())) ai->StopMovement();
			enemy->GetCharacterMovement()->StopMovementImmediately();
			auto* hit = enemy->m_combat->HasTwoSwords() && data->m_dualGuardHit ? data->m_dualGuardHit.Get() : data->m_guardHit.Get();

			//ガードの見た目が終わるまで防御を保つ。
			const float duration = hit ? enemy->PlayAnimMontage(hit) : 0.f;
			m_guardPose = time + FMath::Max(data->m_guardHold, duration);
		}
		return result;
	}
	return EDefenseResult::None;
}

//相手の再生中の動作が強攻撃か調べる。
bool UDefense::IsObservedHeavyAttack(AActor* _attacker) const
{
	//処理の対象となる敵。
	const AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());

	//攻撃してきた相手。
	const ACharacter* attacker = Cast<ACharacter>(_attacker);

	//アニメーションを再生する部品。
	UAnimInstance* anim = attacker ? attacker->GetMesh()->GetAnimInstance() : nullptr;

	//対象のモンタージュ。
	UAnimMontage* montage = anim ? anim->GetCurrentActiveMontage() : nullptr;

	return enemy && enemy->m_definition && montage && enemy->m_definition->m_observedHeavyMontage.Contains(montage);
}

//連続して受けた強攻撃の記録を消す。
void UDefense::ClearHeavyChain()
{
	m_guardedHeavyHits = 0;
	m_lastHeavyTime = -1;
	m_heavyAttacker.Reset();

	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(m_heavyTimer); }
}

//強攻撃の連続命中によるガード崩れを調べる。
bool UDefense::RecordHeavyHit(AActor* _attacker, bool _heavyAttack)
{
	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());

	//BPから設定した敵のデータ。
	const UEnemyData* data = enemy ? enemy->m_definition : nullptr;

	if (!data || !enemy->HasAuthority() || !enemy->IsCombatActive() || m_bGuardBroken || !IsValid(_attacker))
	{
		ClearHeavyChain();
		return false;
	}

	if (!data->m_useGuardBreak || !_heavyAttack)
	{
		ClearHeavyChain();
		return false;
	}

	//処理を待つ制限時間。
	const float timeout = FMath::Max(DefenseTuning::minHold, data->m_heavyTimeout);

	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();
	if (m_heavyAttacker.Get() != _attacker || m_lastHeavyTime < 0.0 ||
		now - m_lastHeavyTime > timeout)
	{
		m_guardedHeavyHits = 0;
	}
	m_heavyAttacker = _attacker;
	m_lastHeavyTime = now;
	++m_guardedHeavyHits;

	if (m_guardedHeavyHits >= FMath::Max(1, data->m_heavyHitsCount))
	{
		ClearHeavyChain();
		StartGuardBreak();
		return true;
	}
	GetWorld()->GetTimerManager().SetTimer(
		m_heavyTimer, this, &UDefense::ClearHeavyChain, timeout, false);
	return false;
}

//プレイヤー本人の盾への命中だけを、攻撃の強さに関係なく数える。
bool UDefense::RecordShieldHit(AActor* _attacker, bool _blocked)
{
	if (!IsValid(_attacker) || _attacker != UGameplayStatics::GetPlayerPawn(this, 0)) { return false; }
	if (!_blocked) { return RecordHeavyHit(_attacker, false); }
	if (m_lastShieldHitFrame == GFrameCounter) { return false; }
	m_lastShieldHitFrame = GFrameCounter;
	return RecordHeavyHit(_attacker, true);
}

//ガードを崩して無防備な時間を開始する。
void UDefense::StartGuardBreak()
{
	const auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->m_definition) { return; }
	BreakFor(enemy->m_definition->m_guardBreakTime);
}

//指定した秒数だけガードを崩す。
void UDefense::BreakFor(float _seconds)
{
	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());

	//動作を続ける時間。
	if (!enemy || !enemy->HasAuthority() || !enemy->IsCombatActive() || !enemy->m_definition ||
		m_bGuardBroken)
	{
		return;
	}
	const float duration = FMath::Max(DefenseTuning::minHold, _seconds);
	m_breakMove = enemy->m_combat->HasTwoSwords() && enemy->m_definition->m_dualGuardBreak ? enemy->m_definition->m_dualGuardBreak : enemy->m_definition->m_guardBreakMontage;

	//ボスは無防備時間が終わる頃に立ち直る。
	float rate = 1.f;
	if (m_matchBreakAnimation && m_breakMove.IsValid() && m_breakMove->RateScale > UE_SMALL_NUMBER)
	{
		rate = m_breakMove->GetPlayLength() / (duration * m_breakMove->RateScale);
	}
	BeginReaction(m_breakMove.Get(), duration, rate);
	m_bGuardBroken = true;
	enemy->ShowGuardBreak();

	m_busyUntilTime = GetWorld()->GetTimeSeconds() + duration;
	enemy->GetCharacterMovement()->DisableMovement();
	GetWorld()->GetTimerManager().SetTimer(m_breakTimer, this, &UDefense::EndGuardBreak, duration, false);
}

//ガード崩れが終わるまでの進み具合を返す。
float UDefense::GetBreakProgress() const
{
	const auto* world = GetWorld();
	if (!m_bGuardBroken || !world) { return 0.f; }

	const auto& timers = world->GetTimerManager();
	const float duration = timers.GetTimerRate(m_breakTimer);
	if (duration <= 0.f) { return 0.f; }
	return FMath::Clamp(timers.GetTimerElapsed(m_breakTimer) / duration, 0.f, 1.f);
}

//体勢が半分になった時の短いひるみを再生する。
void UDefense::Flinch(UAnimMontage* _montage, float _seconds)
{
	if (m_bGuardBroken || !_montage) { return; }
	BeginReaction(_montage, _seconds);
}

//ガード崩れを終えて行動できる状態へ戻す。
void UDefense::EndGuardBreak()
{
	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	m_bGuardBroken = false;
	m_busyUntilTime = 0.0;
	if (!enemy || !enemy->IsCombatActive()) { return; }

	if (m_breakMove.IsValid()) { enemy->StopAnimMontage(m_breakMove.Get()); }

	//BPで決めた移動に戻し、飛行敵を地上歩行にしない。
	enemy->GetCharacterMovement()->SetDefaultMovementMode();
}

//防御後の反応アニメーションを開始する。
void UDefense::BeginReaction(UAnimMontage* _montage, float _minduration, float _rate)
{
	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy) { return; }

	enemy->CancelAction();
	if (AAIController* aiController = Cast<AAIController>(enemy->GetController()))
	{
		aiController->StopMovement();
	}

	enemy->GetCharacterMovement()->StopMovementImmediately();

	//動作を続ける時間。
	const float duration = _montage ? enemy->PlayAnimMontage(_montage, _rate) : 0.f;
	m_busyUntilTime = GetWorld()->GetTimeSeconds() + FMath::Max(DefenseTuning::minWindow, FMath::Max(_minduration, duration));
}

//防御の結果を通知する。
void UDefense::PublishResult(AActor* _attacker, EDefenseResult _result)
{
	m_lastResult = _result;
	if (_result == EDefenseResult::None) { return; }

	if (IsValid(_attacker) &&
		_attacker->GetClass()->ImplementsInterface(UEBDefenseFeedback::StaticClass()))
	{
		IEBDefenseFeedback::Execute_AttackDefended(_attacker, GetOwner(), _result);
	}
	m_onDefense.Broadcast(_result, _attacker);
}

//攻撃を防がれた時の反応を行う。
void UDefense::ReactToDefendedAttack(EDefenseResult _result)
{
	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->IsCombatActive() || !enemy->HasAuthority() || !enemy->m_definition || !enemy->IsActing())
	{
		return;
	}

	if (_result == EDefenseResult::Deflect || _result == EDefenseResult::Parry)
	{
		//弾かれた時と受け流された時で、ひるむ時間を変える。
		const auto* data = enemy->m_definition.Get();
		const float stun = _result == EDefenseResult::Deflect ? data->m_deflectedStun : data->m_parriedStun;
		BeginReaction(data->m_staggerMontage, stun);
		enemy->ShowGuardBreak();
	}
}

//ガードと反撃の状態を初期化する。
void UDefense::ResetDefense()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(m_breakTimer); }

	ClearHeavyChain();

	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (enemy && m_breakMove.IsValid() && m_bGuardBroken)
	{
		enemy->StopAnimMontage(m_breakMove.Get());
	}

	if (m_bGuardBroken && enemy && enemy->IsCombatActive())
	{
		//飛行敵も、BPの移動設定で再開する。
		enemy->GetCharacterMovement()->SetDefaultMovementMode();
	}

	GetWorld()->GetTimerManager().ClearTimer(m_counterTimer);
	m_guardPending = false;
	m_guardUntil = m_guardPose = m_counterUntil = 0.;
	m_guardEnd = m_guardReady = 0.;
	m_guardTarget.Reset();

	m_bGuardBroken = false;

	//連続で抽選し続けないよう、次の時刻を決める。
	m_nextAttemptTime = 0.0;
	m_busyUntilTime = 0.0;
	m_attempts = 0;
	m_successes = 0;
	m_lastResult = EDefenseResult::None;
}

//終了時にタイマーや登録を解除する。
void UDefense::EndPlay(const EEndPlayReason::Type _reason)
{
	ResetDefense();
	Super::EndPlay(_reason);
}

//受けた攻撃を覚えて次の防御に備える。
void UDefense::RememberHit(AActor* _attacker)
{
	//処理の対象となる敵。
	auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->m_definition || !IsValid(_attacker)) { return; }

	//使用する行動の設定。
	const auto* action = enemy->GetActiveAction();
	if (action && action->m_kind != EEnemyAction::Guard) m_guardPending = true;
	m_guardTarget = _attacker;
	m_guardUntil = GetWorld()->GetTimeSeconds() + enemy->m_definition->m_guardMemory;
}

//受け流し後に、距離と持っている刀に合う反撃を選ぶ。
FName UDefense::GetCounterAction() const
{
	const auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !GetWorld() || !enemy->m_definition) { return NAME_None; }
	if (!enemy->IsCombatActive() || !IsValid(enemy->m_combatTarget)) { return NAME_None; }
	if (m_counterUntil <= GetWorld()->GetTimeSeconds()) { return NAME_None; }

	//二刀では相手がいる側の反撃を優先する。
	const auto* data = enemy->m_definition.Get();
	if (enemy->m_combat->HasTwoSwords())
	{
		const FVector toward = enemy->m_combatTarget->GetActorLocation() - enemy->GetActorLocation();
		const bool right = FVector::DotProduct(enemy->GetActorRightVector(), toward) >= 0.f;
		const FName side = right ? data->m_counterRight : data->m_counterLeft;
		if (enemy->GetReadyAction(side)) { return side; }
	}

	//相手が離れた時や再使用待ちの時は無理に反撃しない。
	if (enemy->GetReadyAction(data->m_counter)) { return data->m_counter; }
	return NAME_None;
}

//反撃の予約と待ち時間を消す。
void UDefense::ClearCounter()
{
	m_counterUntil = 0.;
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(m_counterTimer); }
}

//反応が終わったら、一度だけ反撃を開始する。
void UDefense::TryCounter()
{
	if (!GetWorld()) { return; }
	if (GetWorld()->GetTimeSeconds() >= m_counterUntil) { ClearCounter(); return; }

	//通常の行動と同じ条件で反撃を開始する。
	auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	if (!enemy || !enemy->CanDecide()) { return; }
	const FName counter = GetCounterAction();
	if (!counter.IsNone() && enemy->RequestAction(counter)) { ClearCounter(); }
}

//攻撃後のガード予約が残っているか調べる。
bool UDefense::HasGuardRequest() const
{
	//処理の対象となる敵。
	const auto* enemy = Cast<AEnemyCharacterBase>(GetOwner());
	return m_guardPending && enemy && m_guardTarget.IsValid() && m_guardTarget.Get() == enemy->m_combatTarget && GetWorld() && GetWorld()->GetTimeSeconds() < m_guardUntil;
}

//攻撃を終えた後に防御へつなぐ。
void UDefense::AttackFinished()
{
	if (m_guardPending && m_guardTarget.IsValid()) RememberHit(m_guardTarget.Get());
}

//ガードの予約を使い、終了と再使用の時刻を決める。
void UDefense::ConsumeGuardRequest()
{
	m_guardPending = false;
	if (!GetWorld()) { return; }

	const double now = GetWorld()->GetTimeSeconds();
	m_guardEnd = now + m_guardLimit;
	m_guardReady = now + FMath::Max(m_guardLimit, m_guardGap);
}
