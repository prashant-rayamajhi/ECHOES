#include "Enemy/Boss/BossEnemyCharacter.h"
#include "Enemy/Combat/Defense.h"
#include "Enemy/Combat/Combat.h"
#include "Enemy/Core/EnemyTraversal.h"
#include "Enemy/Audio/EnemyAudio.h"
#include "Enemy/Boss/BossShadowSummon.h"
#include "Enemy/Boss/BossShadow.h"
#include "Enemy/Boss/BossCrowd.h"
#include "Enemy/Boss/BossObservation.h"
#include "Enemy/Boss/BossPosture.h"
#include "Enemy/Animation/EnemyAfterimageTrail.h"
#include "Enemy/Boss/BossApproach.h"

#include "Enemy/Boss/BossSpacing.h"

#include "AIController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "BrainComponent.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Player/ActionCharacter.h"

namespace BossEnemyCharacterLimits
{
	//相手に体力の余裕があるとみなす割合。
	constexpr float healthLine = .5f;

	//被ダメージ倍率の下限。
	constexpr float minScale = .1f;

	//被ダメージ倍率の上限。
	constexpr float maxScale = 2.f;
}


//観戦側の画面にも同じゲージを表示する。
void ABossEnemyCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ABossEnemyCharacter, m_ultimateCharge);
}

//発動できない間は満タンを保ち、攻撃が始まった時に消費する。
void ABossEnemyCharacter::UpdateUltimate(float _delta)
{
	if(!HasAuthority() || m_ultimateAction.IsNone() || IsA<ABossShadow>()) { return; }
	if(!IsCombatActive() || !IsValid(m_combatTarget) || !m_approach->HasDrawn()) { return; }

	m_ultimateCharge = FMath::Min(1.f, m_ultimateCharge + _delta / FMath::Max(1.f, m_chargeSeconds));
	if(m_ultimateCharge < 1.f || !GetPendingComboId().IsNone() || !GetReadyAction(m_ultimateAction)) { return; }
	if(RequestAction(m_ultimateAction)) { m_ultimateCharge = 0.f; }
}

//影の盾で受けた時に演出の位置を渡す。
const UStaticMeshComponent* ABossEnemyCharacter::GetGuardShield() const
{
	return m_tacticShield->IsVisible() && m_combat->m_bGuarding ? m_tacticShield.Get() : nullptr;
}

//相手の動きと距離を見て、追跡か火球を選ぶ。
void ABossEnemyCharacter::TryTactic(AController* _controller)
{
	if(!CanDecide() || !GetPendingComboId().IsNone()) { return; }

	auto* target = m_combatTarget.Get();
	auto* ai = Cast<AAIController>(_controller);
	if(!ai || !IsValid(target) || !ai->LineOfSightTo(target)) { return; }
	if(!m_shieldMove.IsNone() && GetReadyAction(m_shieldMove) && RequestAction(m_shieldMove)) { return; }
	if(m_summon->TryChaseBlink(*this, *target)) { return; }
	if(m_arrowAction.IsNone()) { return; }

	//射線が通り、火球を使える距離かを調べる。
	if(!GetReadyAction(m_arrowAction))
	{
		//近くで攻められ続ける時は、一歩引いて射線を作る。
		const bool canUseRange = m_bossPhase == EBossPhase::PhaseTwo || GetHealth() <= GetMaxHealth() * m_arrowHealth;
		const double now = GetWorld()->GetTimeSeconds();
		const bool close = FVector::Dist2D(target->GetActorLocation(), GetActorLocation()) < GetMeleeDistance();
		if(!canUseRange || !close || m_arrowRetreat.IsNone() || now < m_nextArrowRetreat) { return; }
		if(!m_defense->IsTargetAttacking(target) || !RequestAction(m_arrowRetreat)) { return; }

		m_nextArrowRetreat = now + m_arrowRetreatDelay;
		return;
	}
	if(!RequestAction(m_arrowAction)) { return; }

	//走りを止め、構えを見せてから照準を合わせる。
	ai->StopMovement();
	const FVector direction = target->GetActorLocation() - GetActorLocation();
	SetActorRotation(direction.GetSafeNormal2D().Rotation());
}

//動作を確かめるための幅や待ち時間。
namespace BossEnemyCharacterTuning
{
	//フェーズ切り替えの待ち時間の下限。
	constexpr auto minTransition = .2f;
}

//初期設定と必要な部品を用意する。
ABossEnemyCharacter::ABossEnemyCharacter()
{
	//盾の形はボスBPで設定し、専用の反撃でだけ表示する。
	m_tacticShield = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TacticShield"));
	m_tacticShield->SetupAttachment(GetMesh(), TEXT("hand_l"));
	m_tacticShield->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	m_tacticShield->SetVisibility(false);
	m_findRetreatAngle = true;
	m_crowd = CreateDefaultSubobject<UBossCrowd>(TEXT("Crowd"));
	m_summon = CreateDefaultSubobject<UBossShadowSummon>(TEXT("ShadowSummon"));
	m_posture = CreateDefaultSubobject<UBossPosture>(TEXT("Posture"));
	m_afterimage = CreateDefaultSubobject<UEnemyAfterimageTrail>(TEXT("Afterimage"));
	m_approach = CreateDefaultSubobject<UBossApproach>(TEXT("Approach"));
	m_observation = CreateDefaultSubobject<UBossObservation>(TEXT("Observation"));

	m_spacing = CreateDefaultSubobject<UBossSpacing>(TEXT("Spacing"));
}

//登場演出では、アニメーションを残して移動と戦闘だけ止める。
void ABossEnemyCharacter::BeginIntro()
{
	if(!IsCombatActive()) { return; }

	m_intro = true;
	SetIntroSwordVisible(false);
	CancelAction();
	m_spacing->Stop();
	SetState(EEnemyState::Suspended);
	if(auto* ai = Cast<AAIController>(GetController()))
	{
		ai->StopMovement();
		if(auto* brain = ai->GetBrainComponent()) { brain->PauseLogic(TEXT("BossIntro")); }
	}
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	if(m_introShade && m_introShadeTime > 0.f)
	{
		//カットシーンの最初のフレームから未完成の鎧を用意する。
		BeginIntroShade();
	}

	//登場シーンの足元に、BPで選んだ煙を出す。
	if(m_introEffect && GetNetMode() != NM_DedicatedServer)
	{
		const float halfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector feet = GetActorLocation() - FVector::UpVector * halfHeight;
		const FVector scale(m_introEffectScale);
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_introEffect, feet, GetActorRotation(), scale);
	}
}

//登場中だけ、シーケンサーから右手の刀を表示する。
void ABossEnemyCharacter::SetIntroSwordVisible(bool _visible)
{
	IntroSwordVisible = _visible;
	if(HasActorBegunPlay() && !m_intro) { return; }

	for (auto* part : GetComponentsByTag(UPrimitiveComponent::StaticClass(), m_approach->m_swordTag))
	{
		if(auto* mesh = Cast<UPrimitiveComponent>(part)) { mesh->SetVisibility(_visible, true); }
	}
}

//演出が終わったら、歩行と戦闘の判断を戻す。
void ABossEnemyCharacter::EndIntro()
{
	if(!m_intro) { return; }

	EndIntroBlade();
	m_intro = false;
	EndIntroShade();
	if(m_state != EEnemyState::Suspended) { return; }

	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	SetState(EEnemyState::Alive);
	if(auto* ai = Cast<AAIController>(GetController()))
	{
		if(auto* brain = ai->GetBrainComponent()) { brain->ResumeLogic(TEXT("BossIntroEnd")); }
	}
}

//ボス専用の設定を返す。
UBossData* ABossEnemyCharacter::GetBossData() const
{
	return Cast<UBossData>(m_definition);
}

//フェーズ2の攻撃だけ少し速くする。
float ABossEnemyCharacter::GetAttackRate(const FEnemyActionData& _action) const
{
	const float rate = Super::GetAttackRate(_action);
	const bool attack = _action.UsesAttackRate();
	return m_bossPhase == EBossPhase::PhaseTwo && attack && _action.m_damage > 0.f ? FMath::Min(2.f, rate * m_phaseAttackRate) : rate;
}

//両形態ともガードした攻撃ではHPを減らさない。
bool ABossEnemyCharacter::HasStrongGuard() const
{
	return true;
}

//ガードに成功した分だけ体勢を少し減らす。
void ABossEnemyCharacter::OnStrongBlock()
{
	m_posture->BlockHit();
}

//ゲーム開始時に必要な状態を準備する。
void ABossEnemyCharacter::BeginPlay()
{
	Super::BeginPlay();
	if(HasAuthority())
	{
		m_spawnHandle = GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ABossEnemyCharacter::WatchClone));
		for (TActorIterator<AGhostCharacter> clone(GetWorld()); clone; ++clone)
		{
			WatchClone(*clone);
		}
	}
	PhaseLook(false);
}

//分身の胴体には距離を保ち、動く腕や剣には足を取られないようにする。
void ABossEnemyCharacter::WatchClone(AActor* _actor)
{
	auto* clone = Cast<AGhostCharacter>(_actor);
	if(!clone) { return; }

	GetCapsuleComponent()->IgnoreComponentWhenMoving(clone->GetMesh(), true);
	clone->OnEndPlay.AddUniqueDynamic(this, &ABossEnemyCharacter::ForgetClone);
}

//移動の除外に残った分身の参照を外す。
void ABossEnemyCharacter::ForgetClone(AActor* _actor, EEndPlayReason::Type _reason)
{
	if(auto* clone = Cast<AGhostCharacter>(_actor))
	{
		GetCapsuleComponent()->IgnoreComponentWhenMoving(clone->GetMesh(), false);
	}
}

//体力がなくなった時の処理を行う。
void ABossEnemyCharacter::HandleHealthDepleted()
{
	m_spacing->Stop();

	//BPから設定した敵のデータ。
	const UBossData* data = GetBossData();

	//一度目の体力切れでは死亡せず、立ち上がりへ進む。
	if(m_bossPhase == EBossPhase::PhaseOne && data && data->m_bSecondLife)
	{
		SetLife(EBossPhase::Transition);
		m_defense->RecordHeavyHit(nullptr, false);

		//フェーズ1で見た相手の癖を、次のフェーズへ残す。
		m_observation->Freeze();

		if(AAIController* controller = Cast<AAIController>(GetController()))
		{
			if(UBrainComponent* brain = controller->GetBrainComponent())
			{
				brain->StopLogic(TEXT("Phase transition"));
			}
		}

		//残っている攻撃を止めて切り替えに備える。
		CancelAction();
		if(AAIController* controller = Cast<AAIController>(GetController()))
		{
			controller->StopMovement();
		}
		GetCharacterMovement()->StopMovementImmediately();
		GetCharacterMovement()->DisableMovement();
		SetHealthPool(data->m_phaseTwoHealth);

		//次の処理まで待つ時間。
		float delay = FMath::Max(BossEnemyCharacterTuning::minTransition, data->m_transitionTime);
		if(data->m_transitionMontage)
		{
			delay = FMath::Max(delay, PlayAnimMontage(data->m_transitionMontage));
		}
		GetWorldTimerManager().SetTimer(m_transitionTimer, this, &ABossEnemyCharacter::FinishTransition, delay, false);
		return;
	}

	//最終フェーズの体力切れは通常の死亡として扱う。
	m_bossPhase = EBossPhase::Dead;
	Super::HandleHealthDepleted();
	m_onLifeChanged.Broadcast(m_bossPhase);
	BossDefeated();
}

//ボスのフェーズを切り替える。
void ABossEnemyCharacter::SetLife(EBossPhase _newLife)
{
	m_posture->Reset();
	m_afterimage->Stop();
	m_bossPhase = _newLife;
	SetState(m_bossPhase == EBossPhase::Dead ? EEnemyState::Dead : m_bossPhase == EBossPhase::Transition ? EEnemyState::Suspended : EEnemyState::Alive);
	m_onLifeChanged.Broadcast(m_bossPhase);
	if(m_bossPhase == EBossPhase::PhaseOne || m_bossPhase == EBossPhase::PhaseTwo)
	{
		PhaseLook(m_bossPhase == EBossPhase::PhaseTwo);
	}
}

//立ち上がりを終えてフェーズ2を開始する。
void ABossEnemyCharacter::FinishTransition()
{
	if(m_bossPhase != EBossPhase::Transition) { return; }
	if(m_audio) { m_audio->Play(EEnemySound::Rise, GetActorLocation()); }

	StopAnimMontage();

	//残っている攻撃を止めて切り替えに備える。
	CancelAction();
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->MaxWalkSpeed = m_moveSpeed;

	//移動を使える状態へ戻してからフェーズ2を始める。
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	m_spacing->Reset();
	SetLife(EBossPhase::PhaseTwo);

	//抜刀の途中で倒れた場合も、立ち上がったら右の刀を表示する。
	if(m_approach->HasDrawn()) { m_approach->ShowSword(); }
	m_readyTime = GetWorld()->GetTimeSeconds() + (GetBossData() ? FMath::Max(0.f, GetBossData()->m_phaseRecovery) : 0.f);
	if(AAIController* controller = Cast<AAIController>(GetController()))
	{
		if(UBrainComponent* brain = controller->GetBrainComponent()) { brain->RestartLogic(); }
	}
}

//受け流しなどを選ぶ確率を返す。
float ABossEnemyCharacter::GetSpecialDefenseChance() const
{
	//BPから設定した敵のデータ。
	const UBossData* data = GetBossData();
	if(data && m_bossPhase == EBossPhase::PhaseOne && GetHealth() > GetMaxHealth() * data->m_counterHealth) { return 0.f; }

	//ボス用の設定がなければ共通の確率を使う。
	if(!data) { return Super::GetSpecialDefenseChance(); }

	//現在のフェーズに合わせて確率を選ぶ。
	return m_bossPhase == EBossPhase::PhaseTwo ? data->m_phaseTwoChance : data->m_phaseOneChance;
}

//囲まれた時は、次の一振りの前に押し返す。
bool ABossEnemyCharacter::RequestCrowdPush(FName _action)
{
	if(m_defense->IsBusy() || IsRepositioning() || m_traversal->IsTraversing()) { return false; }
	if(IsActing())
	{
		const auto* current = GetActiveAction();
		if(!current || current->m_actionId == _action || current->m_kind != EEnemyAction::Slash) { return false; }
		if(m_combat->IsHitWindowOpen() || FindComboAction(_action) == INDEX_NONE) { return false; }

		CancelAction();
	}
	const double ready = m_readyTime;
	m_readyTime = GetWorld()->GetTimeSeconds();
	if(RequestAction(_action)) { return true; }

	m_readyTime = ready;
	return false;
}

//現在の状態で選べる攻撃か調べる。
bool ABossEnemyCharacter::CanUseTwoSwords() const
{
	if(m_arrowAction.IsNone() || m_bossPhase != EBossPhase::PhaseOne) { return true; }

	const auto* player = Cast<AActionCharacter>(m_combatTarget);
	const bool healthy = player && player->GetCurrentHP() > player->GetMaxHP() * BossEnemyCharacterLimits::healthLine;
	const bool pressed = m_summon->GetCloneCount() > 0 || (healthy && m_defense->IsTargetAttacking(m_combatTarget));
	const float limit = pressed ? FMath::Lerp(m_dualHealth, 1.f, m_dualPressure) : m_dualHealth;
	return GetHealth() <= GetMaxHealth() * limit;
}

//戦っているフェーズで、今使える技かを調べる。
bool ABossEnemyCharacter::IsActionAllowed(const FEnemyActionData& _action) const
{
	//刀を抜き終わってから攻撃を選ぶ。
	if(m_approach && !m_approach->HasDrawn()) { return false; }
	if(_action.m_actionId == m_ultimateAction && !m_ultimateAction.IsNone())
	{
		const bool phaseReady = m_bossPhase == EBossPhase::PhaseOne || m_bossPhase == EBossPhase::PhaseTwo;
		return phaseReady && !IsA<ABossShadow>() && m_ultimateCharge >= 1.f;
	}

	//序盤は一刀。影の盾はフェーズ2で攻撃を仕掛けてきた相手への反撃に使う。
	if(_action.m_dualBlade && !CanUseTwoSwords()) { return false; }
	if(!m_shieldMove.IsNone() && _action.m_actionId == m_shieldMove)
	{
		if(m_bossPhase != EBossPhase::PhaseTwo || m_combat->HasTwoSwords()) { return false; }

		auto* target = m_combatTarget.Get();
		if(!IsValid(target)) { return false; }

		//近距離で正面から向き合う相手にも、先に盾を構えて反撃の構えを見せる。
		const FVector facing = (GetActorLocation() - target->GetActorLocation()).GetSafeNormal2D();
		const bool facingBoss = FVector::DotProduct(target->GetActorForwardVector(), facing) > 0.f;
		if(!facingBoss && !m_defense->IsTargetAttacking(target)) { return false; }
	}
	const bool firstPhase = m_bossPhase == EBossPhase::PhaseOne;
	const bool arrow = !m_arrowAction.IsNone() && _action.m_actionId == m_arrowAction;
	if(arrow && firstPhase && GetHealth() > GetMaxHealth() * m_arrowHealth) { return false; }

	//押し返しは人数がそろった時だけ選ぶ。
	if(m_crowd && _action.m_actionId == m_crowd->m_action) { return m_crowd->CanPush(); }

	//BPから設定した敵のデータ。
	const UBossData* data = GetBossData();
	if(!data) { return true; }

	//このフェーズで選べる攻撃。
	const TArray<FName>& allowedActions = m_bossPhase == EBossPhase::PhaseTwo ? data->m_phaseTwoActions : data->m_phaseOneActions;
	return allowedActions.IsEmpty() || allowedActions.Contains(_action.m_actionId);
}

//状況に合わせて攻撃の選びやすさを返す。
float ABossEnemyCharacter::GetActionWeightMultiplier(const FEnemyActionData& _action) const
{

	//両フェーズで観察を使い、分身が多ければ広い攻撃も選ぶ。
	float weight = m_observation->GetActionWeight(_action) * m_observation->MoveWeight(_action.m_actionId);
	if(_action.m_dualBlade && (m_combat->HasTwoSwords() || m_bossPhase == EBossPhase::PhaseTwo))
	{
		weight *= m_dualWeight;
	}
	if(m_summon->GetCloneCount() >= m_summon->m_cloneLimit && m_summon->m_crowdMoves.Contains(_action.m_actionId))
	{
		weight *= m_summon->m_crowdWeight;
	}
	return weight;
}

//相手の攻撃や移動を観察する。
void ABossEnemyCharacter::ObserveTarget(AActor* _target)
{
	if(IsCombatActive()) { m_observation->Observe(_target, GetBossData()); }
}

//ダメージを受けた後の反応を行う。
void ABossEnemyCharacter::OnAcceptedHit(AActor* _attacker)
{
	if(m_bossPhase == EBossPhase::PhaseOne && _attacker == m_combatTarget)
	{
		m_observation->RecordHit();
	}
}

//プレイヤーに届いた技と、かわされた技を影と共有する。
void ABossEnemyCharacter::RecordMoveResult(FName _move, bool _hit)
{
	const auto* player = Cast<APawn>(m_combatTarget.Get());
	if(!player || !player->IsPlayerControlled()) { return; }

	auto* boss = IsA<ABossShadow>() ? Cast<ABossEnemyCharacter>(GetOwner()) : this;
	if(boss) { boss->m_observation->RecordMove(_move, _hit); }
}

//行動終了後の状態を整える。
void ABossEnemyCharacter::OnActionEnded()
{
	m_tacticShield->SetVisibility(false);
	m_observation->MarkBossActionEnded();
	if(m_actionSuccess && !IsA<ABossShadow>()) { m_summon->PlanAfterAttack(); }
}

//次の戦闘に向けて状態を初期化する。
void ABossEnemyCharacter::ResetEncounter()
{
	m_crowd->Reset();
	if(!HasAuthority()) { return; }

	m_ultimateCharge = 0.f;
	m_nextArrowRetreat = 0.;

	GetWorld()->GetTimerManager().ClearTimer(m_transitionTimer);
	Super::ResetEncounter();
	m_summon->Reset();
	m_observation->Reset();
	m_approach->Reset();

	m_spacing->Reset();

	SetLife(EBossPhase::PhaseOne);
}

//終了時にタイマーや登録を解除する。
void ABossEnemyCharacter::EndPlay(const EEndPlayReason::Type _reason)
{
	EndIntroShade();
	GetWorld()->GetTimerManager().ClearTimer(m_transitionTimer);
	if(GetWorld() && m_spawnHandle.IsValid())
	{
		GetWorld()->RemoveOnActorSpawnedHandler(m_spawnHandle);
	}
	Super::EndPlay(_reason);
}

//間合いを取り直しているか返す。
bool ABossEnemyCharacter::IsRepositioning() const
{
	//影が振り始めた直後は、予約した追撃の時間まで構える。
	if(m_summon && m_summon->IsWaitingForEcho()) { return true; }

	//影を呼んだ本体は、交代が始まるまで動ける。
	if(m_summon && m_summon->IsChanging()) { return true; }
	if(m_approach && m_approach->IsDrawing()) { return true; }

	return m_spacing && m_spacing->IsSpacing();
}

//攻撃終了後の次の行動を準備する。
void ABossEnemyCharacter::OnAttackFinished()
{
	m_spacing->Queue();
}

//被弾した分を体勢ゲージにも伝える。
float ABossEnemyCharacter::TakeDamage(float _damage, const FDamageEvent& _event, AController* _instigator, AActor* _causer)
{
	//致命傷によるフェーズ切り替えでは体勢を減らさない。
	const EBossPhase phase = m_bossPhase;

	//崩れた後の追撃は、通常時よりHPを削りやすくする。
	float scale = FMath::Clamp(m_takenScale, BossEnemyCharacterLimits::minScale, BossEnemyCharacterLimits::maxScale);
	if(m_defense->m_bGuardBroken) { scale *= FMath::Clamp(m_brokenDamageScale, 1.f, 2.f); }
	const float taken = Super::TakeDamage(_damage * scale, _event, _instigator, _causer);
	if(taken > 0.f && phase == m_bossPhase && IsCombatActive()) { m_posture->Hit(taken); }
	return taken;
}
