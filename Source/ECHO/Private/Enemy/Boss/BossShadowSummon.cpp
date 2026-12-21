#include "Enemy/Boss/BossShadowSummon.h"
#include "Enemy/Boss/BossShadow.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "Ghost/GhostCharacter/GhostCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "Enemy/Combat/Defense.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace BossShadowTuning
{
	//分身を探す間隔。
	constexpr float checkDelay = .5f;
	//生成する床を探す横幅。
	constexpr float floorWidth = 100.f;
}

//正面を基準に、BPで決めた順番で影の置き場所を探す。
bool UBossShadowSummon::FindSpawnFloor(const ABossEnemyCharacter& _boss, const ABossShadow& _shade, FVector& _spot) const
{
	const FVector from = _boss.GetNavAgentLocation();
	const FVector forward = _boss.GetActorForwardVector();
	const float width = BossShadowTuning::floorWidth;
	for (const float angle : m_spawnAngles)
	{
		const FVector direction = forward.RotateAngleAxis(angle, FVector::UpVector);
		const FVector point = from + direction * m_spawnRange;
		if (FindLanding(_shade, point, width, &_boss, _spot)) { return true; }
	}
	return false;
}

//本体が戦闘できない時は、二体とも同じ方法で消す。
void UBossShadowSummon::FadeShadows()
{
	for (auto* shadow : { m_shadow.Get(), m_secondShadow.Get() })
	{
		if (IsValid(shadow)) { shadow->FadeOut(); }
	}
}

//分身の確認は毎フレームではなく一定間隔で行う。
UBossShadowSummon::UBossShadowSummon()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = BossShadowTuning::checkDelay;
}

//本体の戦闘が終われば影も消す。
void UBossShadowSummon::Reset()
{

	//前の戦闘で予約した追撃を残さない。
	m_echoShadow.Reset();
	m_echoSerial = INDEX_NONE;
	m_echoAction = NAME_None;
	m_echoTime = m_nextEcho = 0.;
	FadeShadows();
	m_restEnd = m_rescueEnd = m_nextSwap = m_blockedSince = m_relayEnd = 0.;
	m_lastPlace = FVector::ZeroVector;
	m_changeMove.Reset();
	m_reserveShade.Reset();
	m_nextTime = 0.;
	m_nextJoinTime = 0.;
	m_lastJoin = INDEX_NONE;
	m_joinMisses = 0;
	m_joinReady = false;
	m_cloneCount = 0;
}

//削除時は影のAIも残さず片付ける。
void UBossShadowSummon::EndPlay(const EEndPlayReason::Type _reason)
{
	for (auto* shadow : { m_shadow.Get(), m_secondShadow.Get() })
	{
		if (!IsValid(shadow)) { continue; }
		if (auto* ai = shadow->GetController())
		{
			ai->UnPossess();
			ai->Destroy();
		}
		shadow->Destroy();
	}
	Super::EndPlay(_reason);
}

//影との時間差を保つ間は、別の技を選ばない。
bool UBossShadowSummon::IsWaitingForEcho() const
{
	return !m_echoAction.IsNone() && m_echoShadow.IsValid() && GetWorld()->GetTimeSeconds() < m_echoTime;
}

//影の攻撃に続けられる時だけ、同じ技で追撃する。
bool UBossShadowSummon::TryEcho(ABossEnemyCharacter& _boss, double _now)
{
	//相手が変わった時や、待ちすぎた追撃は取り消す。
	if (!m_echoAction.IsNone())
	{
		auto* shadow = m_echoShadow.Get();
		const bool sameTarget = shadow && shadow->m_combatTarget == _boss.m_combatTarget;
		if (!sameTarget || !shadow->IsCombatActive() || _now > m_echoTime + m_echoWait)
		{
			m_echoAction = NAME_None;
			m_echoState = TEXT("Cancelled");
			return false;
		}
		if (_now < m_echoTime) { m_echoState = TEXT("Delay"); return false; }
		if (!_boss.CanDecide()) { m_echoState = TEXT("Busy"); return false; }

		//距離や持ち替えは、通常の攻撃受付でもう一度調べる。
		const FName action = m_echoAction;
		m_echoAction = NAME_None;
		const bool started = _boss.RequestAction(action);
		m_echoState = started ? TEXT("Following") : TEXT("Unavailable");
		if (started) { m_nextEcho = _now + m_echoCooldown; }
		return started;
	}
	if (_now < m_nextEcho || IsChanging()) { return false; }

	//同じ相手を狙う影の、BPで指定した技だけを追う。
	for (auto* shadow : { m_shadow.Get(), m_secondShadow.Get() })
	{
		if (!IsValid(shadow) || !shadow->IsActing()) { continue; }
		if (shadow->m_combatTarget != _boss.m_combatTarget) { continue; }
		if (m_echoShadow == shadow && m_echoSerial == shadow->m_actionSerial) { continue; }
		const auto* move = shadow->GetActiveAction();
		if (!move || move->m_damage <= 0.f) { continue; }
		if (!m_echoMoves.Contains(move->m_actionId)) { continue; }

		//予約だけを作り、再生中の本体の攻撃は止めない。
		m_echoShadow = shadow;
		m_echoSerial = shadow->m_actionSerial;
		m_echoAction = move->m_actionId;
		m_echoState = TEXT("Reserved");
		m_echoTime = _now + m_echoDelay;
		break;
	}
	return false;
}

//空いている場所へ影を呼び、同時に二体までにする。
void UBossShadowSummon::TickComponent(float _delta, ELevelTick _type, FActorComponentTickFunction* _tick)
{
	Super::TickComponent(_delta, _type, _tick);
	auto* boss = Cast<ABossEnemyCharacter>(GetOwner());
	if (!boss || !boss->HasAuthority() || boss->IsA<ABossShadow>()) { return; }
	if (!boss->IsCombatActive())
	{
		m_spawnState = TEXT("NotInCombat");
		FadeShadows();
		return;
	}
	const double now = GetWorld()->GetTimeSeconds();

	//一体目が消えたら、残った影を一体目として扱う。
	if (!m_shadow.IsValid() && m_secondShadow.IsValid())
	{
		m_shadow = m_secondShadow;
		m_secondShadow.Reset();
	}

	//味方として活動中の分身から、担当が重ならない相手を探す。
	AActor* target = nullptr;
	const float rangeSquared = FMath::Square(m_range);
	float best = rangeSquared;
	m_cloneCount = 0;
	for (TActorIterator<AGhostCharacter> it(GetWorld()); it; ++it)
	{
		auto* ghost = *it;
		if (!UEnemyTargeting::IsAvailableClone(ghost)) { continue; }
		const float distance = FVector::DistSquared2D(boss->GetActorLocation(), ghost->GetActorLocation());
		if (distance <= rangeSquared) { ++m_cloneCount; }
		if (m_shadow.IsValid() && m_shadow->m_combatTarget == ghost) { continue; }
		if (distance < best)
		{
			best = distance;
			target = ghost;
		}
	}
	if (TryStep(*boss, now)) { return; }

	//交代が不要なら、影の一撃に少し遅れて続く。
	if (TryEcho(*boss, now)) { m_spawnState = TEXT("FollowingShadow"); return; }
	const bool second = m_shadow.IsValid();
	if (!m_shadowClass) { m_spawnState = TEXT("NoShadowClass"); return; }
	if (m_secondShadow.IsValid()) { m_spawnState = TEXT("TwoShadowsActive"); return; }
	if (boss->m_defense->IsBusy()) { m_spawnState = TEXT("Defending"); return; }
	if (second && (!target || m_cloneCount < FMath::Max(2, m_twoCloneCount)))
	{
		m_spawnState = TEXT("ShadowActive");
		return;
	}
	const bool firstPhase = boss->m_bossPhase == EBossPhase::PhaseOne;

	//フェーズ1で対応する分身の数はBPの設定で決める。
	if (firstPhase && target && m_cloneCount < m_cloneLimit) { m_spawnState = TEXT("CloneCount"); return; }

	//指定した本体の攻撃に合わせ、分身がいなければ連携する。
	const bool join = !target;

	//対分身と連携は、それぞれの待ち時間を使う。
	const double nextTime = join ? m_nextJoinTime : m_nextTime;
	if (now < nextTime) { m_spawnState = TEXT("Cooldown"); return; }
	if (join)
	{
		const auto* action = boss->GetActiveAction();
		auto* player = UGameplayStatics::GetPlayerPawn(this, 0);
		if (!m_enableJoin || !action || !m_joinMoves.Contains(action->m_actionId) || !IsValid(player) || !player->CanBeDamaged())
		{
			m_spawnState = TEXT("WaitingForJoinMove");
			return;
		}
		if (FVector::DistSquared2D(boss->GetActorLocation(), player->GetActorLocation()) > FMath::Square(m_joinRange))
		{
			m_spawnState = TEXT("OutsideJoinRange");
			return;
		}
		if (firstPhase && !m_phaseOneJoin) { m_spawnState = TEXT("PhaseOneJoinDisabled"); return; }
		//同じ攻撃では抽選を一度だけ行う。
		if (m_lastJoin != boss->m_actionSerial)
		{
			m_lastJoin = boss->m_actionSerial;
			const bool waited = m_joinLimit > 0 && m_joinMisses >= m_joinLimit - 1;
			const float chance = FMath::Clamp(m_joinChance, 0.f, 1.f);
			m_joinReady = waited || FMath::FRand() < chance;
			if (!m_joinReady) { ++m_joinMisses; }
		}
		if (!m_joinReady) { m_spawnState = TEXT("JoinRoll"); return; }
		target = player;
	}

	//壁や床に埋まる場所には生成しない。
	const auto* defaults = m_shadowClass->GetDefaultObject<ABossShadow>();
	FVector location;
	if (!FindSpawnFloor(*boss, *defaults, location)) { m_spawnState = TEXT("NoSafeFloor"); return; }
	const FTransform pose((target->GetActorLocation() - location).Rotation(), location);
	auto* shadow = GetWorld()->SpawnActorDeferred<ABossShadow>(m_shadowClass, pose, boss, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding);
	if (!shadow)
	{
		m_spawnState = TEXT("SpawnFailed");
		m_nextTime = now + PrimaryComponentTick.TickInterval;
		return;
	}

	//火球が味方の影を通過できるように本体を覚える。
	shadow->m_summoner = boss;
	shadow->Setup(target, FMath::FRandRange(FMath::Max(1.f, m_lifeMin), FMath::Max(m_lifeMin, m_lifeMax)));
	if (join) { shadow->StartJoin(m_joinAction, m_joinDelay, m_range); }
	UGameplayStatics::FinishSpawningActor(shadow, pose);
	if (!IsValid(shadow)) { return; }
	m_spawnState = TEXT("Summoned");

	//実際に呼べた時だけ抽選待ちの記録を消す。
	m_joinMisses = 0;
	m_joinReady = false;

	if (second) { m_secondShadow = shadow; }
	else
	{
		m_shadow = shadow;
	}

	//五体以上なら、次の確認で二体目も呼べるようにする。
	const bool needSecond = !second && !join && m_cloneCount >= FMath::Max(2, m_twoCloneCount);
	if (join)
	{
		m_nextJoinTime = now + FMath::Max(0.f, m_joinCooldown);
	}
	else
	{
		const float delay = needSecond ? PrimaryComponentTick.TickInterval : m_cooldown;
		m_nextTime = now + FMath::Max(0.f, delay);
	}
}
