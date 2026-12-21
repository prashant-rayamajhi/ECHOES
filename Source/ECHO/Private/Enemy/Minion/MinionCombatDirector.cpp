#include "Enemy/Minion/MinionCombatDirector.h"
#include "Enemy/Minion/MinionFormation.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "Enemy/Combat/Defense.h"
#include "AIController.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Engine/World.h"
#include "Components/CapsuleComponent.h"

namespace MinionCombatDirectorLimits
{
	//同時に参加する敵の割合の上限。
	constexpr float maxRatio = .75f;
}


//隊列にいる盾役に、攻撃が届く線を調べてもらう。
bool UMinionCombatDirector::TryCover(AActor* _attacker, const AEnemyCharacterBase& _ally, bool _heavy)
{
	if(!IsValid(_attacker) || !_ally.IsA<AMinionEnemyCharacter>()) { return false; }

	for (const auto& item : m_members)
	{
		const auto* member = item.Get();
		auto* guard = member ? Cast<AMinionEnemyCharacter>(member->Enemy()) : nullptr;
		if(!guard || guard == &_ally) { continue; }
		if(guard->TryCover(_attacker, _ally, _heavy)) { return true; }
	}
	return false;
}

//本体の担当を残し、同じ分身に集まりすぎないようにする。
bool UMinionCombatDirector::CanAssignClone(AActor* _enemy, AActor* _player, AActor* _clone, float _range, float _ratio, int32 _limit) const
{
	int32 nearby = 0;
	int32 clones = 0;
	int32 same = 0;
	for (const auto& item : m_members)
	{
		const auto* member = item.Get();
		const auto* enemy = member ? member->Enemy() : nullptr;
		if(!enemy || !enemy->IsCombatActive() || FVector::Dist2D(enemy->GetActorLocation(), _enemy->GetActorLocation()) > _range)
		{
			continue;
		}
		++nearby;
		if(enemy == _enemy) { continue; }
		if(IsValid(enemy->m_combatTarget) && enemy->m_combatTarget != _player) { ++clones; }
		if(enemy->m_combatTarget == _clone) { ++same; }
	}
	const int32 budget = FMath::FloorToInt(nearby * FMath::Clamp(_ratio, 0.f, MinionCombatDirectorLimits::maxRatio));
	return clones < budget && same < FMath::Max(1, _limit);
}

//判定に使う幅や待ち時間。
namespace MinionCombatDirectorTuning
{
	//状態を更新する間隔。
	constexpr auto updateDelay = .2;

	//一回転の角度。
	constexpr auto fullTurn = 360.f;

	//反撃を優先する値。
	constexpr auto counterBonus = 100000.f;

	//隙の確認時間の下限。
	constexpr auto minGapTime = .1f;

	//経路を確認する間隔の下限。
	constexpr auto minPathDelay = .2f;

	//別の高さにいる敵は同じ場所として数えない。
	constexpr auto sameFloor = 140.f;

	//周回時に少し先の位置を目指す。
	constexpr auto orbitLead = .55f;
}

//陣形の移動先は、ナビメッシュで補正した後にも重なりを調べる。
bool UMinionCombatDirector::IsOrbitPointClear(const UMinionFormation& _member, const FVector& _point) const
{
	for (const auto& item : m_members)
	{
		const auto* other = item.Get();
		if(!other || other == &_member) { continue; }
		const auto* enemy = other->Enemy();
		if(!enemy || !enemy->IsCombatActive()) { continue; }

		const float spacing = FMath::Max(_member.m_slotSpacing, other->m_slotSpacing);
		const float spacingSq = FMath::Square(spacing);
		const FVector offset = enemy->GetActorLocation() - _point;
		if(FMath::Abs(offset.Z) < MinionCombatDirectorTuning::sameFloor && offset.SizeSquared2D() < spacingSq) { return false; }

		if(!other->m_reservedPoint.IsSet()) { continue; }
		const FVector reserved = other->m_reservedPoint.GetValue() - _point;
		if(FMath::Abs(reserved.Z) < MinionCombatDirectorTuning::sameFloor && reserved.SizeSquared2D() < spacingSq) { return false; }
	}
	return true;
}

//攻撃に入った時に立つ位置を、今の向きと武器の間合いから求める。
static FVector AttackPoint(const AEnemyCharacterBase& _enemy, const AActor& _target)
{
	const FVector target = _target.GetActorLocation();
	const FVector offset = _enemy.GetActorLocation() - target;
	const float reach = FMath::Min(float(offset.Size2D()), _enemy.GetMeleeDistance());
	return target + offset.GetSafeNormal2D() * reach;
}

//同じ相手だけでなく、近くの分身を狙う仲間とも攻撃位置を分ける。
bool UMinionCombatDirector::HasAttackRoom(const UMinionFormation& _member, const AActor& _target) const
{
	const auto* enemy = _member.Enemy();
	if(!enemy || enemy->m_stationary) { return true; }

	const FVector point = AttackPoint(*enemy, _target);
	for (const auto& item : m_members)
	{
		const auto* other = item.Get();
		if(!other || other == &_member) { continue; }
		const auto* ally = other->Enemy();
		if(!ally || !ally->IsCombatActive()) { continue; }
		if(FMath::Abs(ally->GetActorLocation().Z - enemy->GetActorLocation().Z) >= MinionCombatDirectorTuning::sameFloor) { continue; }

		//近くで攻撃中の味方は現在位置で、接近中なら予定の間合いで調べる。
		const float body = enemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const float allyBody = ally->GetCapsuleComponent()->GetScaledCapsuleRadius();
		if(FVector::DistSquared2D(point, ally->GetActorLocation()) < FMath::Square(body + allyBody)) { return false; }
		if(!other->m_hasTurn && !ally->IsActing()) { continue; }
		const auto* target = ally->m_combatTarget.Get();
		const bool approaching = IsValid(target) && !ally->IsActing();
		const FVector allyPoint = approaching ? AttackPoint(*ally, *target) : ally->GetActorLocation();
		const float spacing = FMath::Max(_member.m_attackSpacing, other->m_attackSpacing);
		if(FVector::DistSquared2D(point, allyPoint) < FMath::Square(spacing)) { return false; }
	}
	return true;
}

//集団戦を管理する対象に敵を登録する。
void UMinionCombatDirector::Register(UMinionFormation* _member)
{
	m_members.AddUnique(_member);
}

//集団戦を管理する対象から敵を外す。
void UMinionCombatDirector::Unregister(UMinionFormation* _member)
{
	m_members.Remove(_member);
}

//同じ相手へ攻撃が重ならない待ち時間を設ける。
void UMinionCombatDirector::PauseTarget(AActor* _target, float _duration)
{
	if(IsValid(_target))
	{
		auto& until = m_pauses.FindOrAdd(_target);
		until = FMath::Max(until, GetWorld()->GetTimeSeconds() + FMath::Max(MinionCombatDirectorTuning::minGapTime, _duration));
	}
}

//集団の攻撃役と待機役を更新する。
void UMinionCombatDirector::Update()
{
	//現在の時刻。
	const double now = GetWorld()->GetTimeSeconds();
	if(now < m_nextUpdate) { return; }

	m_nextUpdate = now + MinionCombatDirectorTuning::updateDelay;

	//期限が切れた待ち時間を片付ける。
	for (auto it = m_pauses.CreateIterator(); it; ++it)
	{
		if(!it.Key().IsValid() || it.Value() <= now) { it.RemoveCurrent(); }
	}
	m_members.RemoveAll([](const auto& item) { return !item.IsValid(); });

	//相手ごとに分けた敵の集まり。
	TMap<AActor*, TArray<UMinionFormation*>> groups;

	//生きている敵を、狙っている相手ごとに分ける。
	for (auto& item : m_members)
	{

		//集団戦に参加している敵の情報。
		auto* member = item.Get();
		auto* enemy = member->Enemy();
		if(!member->m_enabled || !enemy || !enemy->IsCombatActive() ||
			!IsValid(enemy->m_combatTarget))
		{
			member->m_hasTurn = false;
			continue;
		}
		if(member->m_hasTurn && enemy->IsActing()) { member->m_lastAttackTime = now; }
		const double last = FMath::Max(member->m_granted, member->m_lastAttackTime);
		if(member->m_hasTurn && now - last > member->m_turnTimeout)
		{
			member->GiveUpTurn();
		}
		groups.FindOrAdd(enemy->m_combatTarget).Add(member);
	}

	//戦えなくなった担当を外して次の敵に備える。
	for (auto it = m_duelists.CreateIterator(); it; ++it)
	{
		//集団戦に参加している敵の情報。
		auto* member = it.Value().Get();

		//処理の対象となる敵。
		auto* enemy = member ? member->Enemy() : nullptr;
		if(!it.Key().IsValid() || !member || !m_members.Contains(member) || !member->m_enabled || !member->m_holdDuel || !member->m_hasTurn || !enemy || !enemy->IsCombatActive() || enemy->m_combatTarget != it.Key().Get())
		{
			it.RemoveCurrent();
		}
	}

	//相手ごとに攻撃役と周囲の待機位置を決める。
	for (auto& pair : groups)
	{
		//狙っている相手。
		AActor* target = pair.Key;
		auto& group = pair.Value;

		//攻撃に参加している敵。
		TArray<UMinionFormation*> active;

		//一対一の担当を維持する設定か。
		const bool duel = group.ContainsByPredicate([](const auto* member) { return member->m_holdDuel; });

		//今の戦闘担当。
		auto* holder = m_duelists.Find(target);

		//一対一の戦闘を担当する部品。
		UMinionFormation* owner = holder ? holder->Get() : nullptr;

		//一対一を維持する設定では、現在の担当だけに順番を与える。
		if(duel)
		{
			for (auto* member : group)
				member->m_hasTurn = (member == owner) || (member->m_counterTurn && member->m_hasTurn);
		}

		//処理に使う上限。
		int32 limit = 2;

		//同じ相手を中心に、仲間同士が重ならない位置を割り当てる。
		const FVector center = target->GetActorLocation();
		const int32 groupSize = group.Num();
		const float slotStep = MinionCombatDirectorTuning::fullTurn / groupSize;

		//今の並び順を保ち、互いの持ち場を横切らずに間隔を広げる。
		auto angleOf = [&center](const UMinionFormation& _member)
		{
			const FVector offset = _member.Enemy()->GetActorLocation() - center;
			return FMath::RadiansToDegrees(FMath::Atan2(offset.Y, offset.X));
		};
		group.StableSort([&angleOf](const UMinionFormation& _a, const UMinionFormation& _b)
		{
			return angleOf(_a) < angleOf(_b);
		});
		FVector facing = FVector::ZeroVector;
		float spacing = 0.f;
		float orbitRate = group[0]->m_orbitRate;
		for (int32 i = 0; i < groupSize; ++i)
		{
			const float angle = angleOf(*group[i]) - slotStep * i;
			facing += FRotator(0, angle, 0).Vector();
			spacing = FMath::Max(spacing, group[i]->m_slotSpacing);
			orbitRate = FMath::Min(orbitRate, group[i]->m_orbitRate);
		}
		const float baseAngle = facing.IsNearlyZero() ? angleOf(*group[0]) : facing.Rotation().Yaw;
		const float minRadius = groupSize > 1 ? spacing / (2.f * FMath::Sin(PI / groupSize)) : 0.f;
		for (int32 i = 0; i < groupSize; ++i)
		{
			//集団戦に参加している敵の情報。
			auto* member = group[i];
			limit = FMath::Min(limit, FMath::Clamp(member->m_attackers, 1, 2));
			if(member->m_hasTurn) { active.Add(member); }

			const float angle = baseAngle + slotStep * i + orbitRate * MinionCombatDirectorTuning::orbitLead;
			const FVector direction = FRotator(0, angle, 0).Vector();
			member->m_ringGoal = center + direction * FMath::Max(minRadius, member->m_radius);
		}

		//攻撃を待つ時間。
		const double* pause = m_pauses.Find(target);

		//担当がいても、攻撃された敵の反撃は確認する。
		//一対一を維持する設定では、現在の担当だけに順番を与える。
		if(duel && !owner) { limit = 1; }

		//反撃の順番を待っているか。
		const bool counterWaiting = group.ContainsByPredicate([](const auto* member)
			{
				return !member->m_hasTurn && member->WantsCounter();
			});

		//攻撃人数や待ち時間を守り、一斉攻撃を防ぐ。
		bool waitForTurn = active.Num() >= limit;
		if(!waitForTurn && !counterWaiting)
		{
			waitForTurn = pause && now < *pause;
			if(!waitForTurn && !active.IsEmpty())
			{
				//先に攻めた仲間が動き出すまで、二体目を待たせる。
				const auto* first = active[0];
				const double elapsed = now - first->m_granted;
				waitForTurn = elapsed < first->m_secondDelay || (!first->Enemy()->IsActing() && elapsed < first->m_turnTimeout);
			}
		}
		if(waitForTurn)
		{
			for (auto* member : group)
			{
				member->m_gapSince = -1.;
			}

			//待つ条件の間は、次の敵を選ばない。
			continue;
		}

		//今までで最も適した候補。
		UMinionFormation* best = nullptr;
		float score = TNumericLimits<float>::Max();
		for (auto* member : group)
		{
			//処理の対象となる敵。
			auto* enemy = member->Enemy();

			//攻撃された相手への反撃か。
			const bool counter = member->WantsCounter();
			if(duel && owner && !counter && !member->m_allowSupport) { continue; }

			//状態が始まった時刻。
			const double since = member->m_gapSince;
			member->m_gapSince = -1.;
			if(member->m_hasTurn || now < member->m_ready || !enemy->CanDecide()) { continue; }

			//基準位置からのずらし量。
			const FVector offset = enemy->GetActorLocation() - target->GetActorLocation();

			//相手までの距離。
			const float distance = offset.Size2D();

			//敵の行動を操作するAI。
			auto* ai = Cast<AAIController>(enemy->GetController());
			if(!ai || !ai->LineOfSightTo(target) || distance > member->m_joinRange)
			{
				continue;
			}
			if(enemy->m_stationary &&
				(!enemy->m_definition || !enemy->m_definition->m_actions.ContainsByPredicate([distance](const auto& action)
					{
						return action.m_weight > 0.f && distance >= action.m_minRange && distance <= action.m_maxRange;
					})))
			{
				continue;
			}
			if(!active.IsEmpty() && !counter && !member->m_allowSupport) { continue; }
			if(!HasAttackRoom(*member, *target)) { continue; }

			//加勢する場合は、先の敵と違う方向に隙があるか調べる。
			if(!active.IsEmpty() && !counter)
			{

				//最初に選んだ候補。
				const FVector first = (active[0]->Enemy()->GetActorLocation() - target->GetActorLocation()).GetSafeNormal2D();
				if(FVector::DotProduct(first, offset.GetSafeNormal2D()) > FMath::Cos(FMath::DegreesToRadians(member->m_gapAngle)))
				{
					continue;
				}
				if(FVector::DotProduct(target->GetActorForwardVector().GetSafeNormal2D(), offset.GetSafeNormal2D()) > FMath::Cos(FMath::DegreesToRadians(member->m_openAngle)))
				{
					continue;
				}
			}

			//移動する敵は相手までの道がある時だけ選ぶ。
			if(!enemy->m_stationary)
			{

				//目的地までの移動経路。
				auto* path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), enemy->GetActorLocation(), target->GetActorLocation(), enemy);
				if(!path || !path->IsValid() || path->IsPartial()) { continue; }
			}

			//隙を見つけてすぐ飛び込まず、続いているか待って確かめる。
			member->m_gapSince = since < 0. ? now : since;
			if(!active.IsEmpty() && !counter && now - member->m_gapSince < FMath::Max(MinionCombatDirectorTuning::minGapTime, member->m_gapTime))
			{
				continue;
			}

			//現在調べている候補。
			const double waited = FMath::Max(0., now - member->m_ready);
			const double waitBonus = FMath::Min(double(member->m_waitLimit), waited * member->m_waitWeight);
			const double rank = member->m_nearestFirst ? distance : distance - waitBonus;
			const float candidate = rank - (counter ? MinionCombatDirectorTuning::counterBonus : 0.f);
			if(candidate < score)
			{
				score = candidate;
				best = member;
			}
		}

		//最も適した敵に攻撃の順番を渡す。
		if(best)
		{
			best->m_counterTurn = duel && owner && best != owner;
			best->PrepareAttack();
			best->ConsumeCounter();
			best->m_hasTurn = true;
			best->m_granted = now;
			if(duel && !owner)
			{
				m_duelists.Add(target, best);
				for (auto* member : group)
				{
					member->m_gapSince = -1.;
				}
			}
		}
	}
}

//相手の近くで戦っている味方を優先して守る。
AEnemyCharacterBase* UMinionCombatDirector::FindCoverAlly(const AEnemyCharacterBase& _shield, AActor* _target, float _range) const
{
	if(!IsValid(_target)) { return nullptr; }

	//盾役の近くにいて、同じ相手と戦える味方だけを選ぶ。
	const FVector start = _shield.GetActorLocation();
	const FVector threat = _target->GetActorLocation();
	const float rangeSq = FMath::Square(_range);
	float bestDistSq = rangeSq;
	AEnemyCharacterBase* best = nullptr;
	for (const auto& member : m_members)
	{
		auto* ally = member.IsValid() ? Cast<AMinionEnemyCharacter>(member->Enemy()) : nullptr;
		if(!ally || ally == &_shield || !ally->IsCombatActive()) { continue; }
		if(ally->m_stationary || ally->m_role == EMinionRole::Shield) { continue; }
		if(ally->m_combatTarget != _target || !member->HasTurn()) { continue; }

		const FVector point = ally->GetActorLocation();
		if(FVector::DistSquared(start, point) > rangeSq) { continue; }
		const float distSq = FVector::DistSquared(threat, point);
		if(distSq >= bestDistSq) { continue; }
		bestDistSq = distSq;
		best = ally;
	}
	return best;
}

//プレイヤーと戦う担当を解除する。
void UMinionCombatDirector::ClearPlayerGuard(UMinionFormation* _member)
{
	if(m_playerGuard.Get() == _member)
	{
		m_playerGuard.Reset();
		m_guardCheck = 0.;
	}
}

//プレイヤーと戦う担当の敵を返す。
AActor* UMinionCombatDirector::GetPlayerGuard(AActor* _player)
{
	if(!IsValid(_player)) { return nullptr; }

	//攻撃に参加できる候補。
	auto eligible = [_player](UMinionFormation* member)
		{
			//処理の対象となる敵。
			auto* enemy = member ? member->Enemy() : nullptr;
			if(!member || !member->m_enabled || !enemy || !enemy->IsCombatActive()) { return false; }

			//挑発された敵はプレイヤーを追う担当から外す。
			auto* targeting = enemy->m_targeting.Get();
			if(enemy->m_stationary || !targeting || targeting->GetTauntTarget()) { return false; }

			//プレイヤーを追える距離か調べる。
			const float distance = FVector::Dist2D(enemy->GetActorLocation(), _player->GetActorLocation());
			return distance <= targeting->m_range;
		};

	if(eligible(m_playerGuard.Get()))
	{
		//処理の対象となる敵。
		auto* enemy = m_playerGuard->Enemy();
		if(enemy->m_combatTarget == _player ||
			(!enemy->IsActing() && !m_playerGuard->HasTurn()))
		{

			//現在の時刻。
			const double now = GetWorld()->GetTimeSeconds();
			if(enemy->IsActing() || now < m_guardCheck) { return enemy; }

			m_guardCheck = now + FMath::Max(MinionCombatDirectorTuning::minPathDelay,
				enemy->m_targeting->m_pathCheck);

			//敵の行動を操作するAI。
			auto* ai = Cast<AAIController>(enemy->GetController());
			if(ai && ai->LineOfSightTo(_player))
			{

				//目的地までの移動経路。
				auto* path = UNavigationSystemV1::FindPathToLocationSynchronously(
					GetWorld(), enemy->GetActorLocation(), _player->GetActorLocation(), enemy);
				if(path && path->IsValid() && !path->IsPartial()) { return enemy; }
			}
			m_playerGuard->ReleaseTurn();
		}
	}
	m_playerGuard.Reset();
	m_guardCheck = 0.;

	//候補の選ばれやすさ。
	float score = TNumericLimits<float>::Max();

	//生きている敵を、狙っている相手ごとに分ける。
	for (auto& item : m_members)
	{
		//集団戦に参加している敵の情報。
		auto* member = item.Get();
		if(!eligible(member)) { continue; }

		//処理の対象となる敵。
		auto* enemy = member->Enemy();
		if(enemy->m_combatTarget == _player && (member->HasTurn() || enemy->IsActing()))
		{
			m_playerGuard = member;
			return enemy;
		}
		if(member->HasTurn() || enemy->IsActing() || member->IsProvoked()) { continue; }

		//敵の行動を操作するAI。
		auto* ai = Cast<AAIController>(enemy->GetController());
		if(!ai || !ai->LineOfSightTo(_player)) { continue; }

		//目的地までの移動経路。
		auto* path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), enemy->GetActorLocation(), _player->GetActorLocation(), enemy);
		if(!path || !path->IsValid() || path->IsPartial()) { continue; }

		//相手までの距離。
		const float distance = FVector::Dist2D(enemy->GetActorLocation(), _player->GetActorLocation());
		if(distance < score)
		{
			m_playerGuard = member;
			score = distance;
		}
	}
	return m_playerGuard.IsValid() ? m_playerGuard->Enemy() : nullptr;
}
