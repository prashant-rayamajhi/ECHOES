
#include "Enemy/AI/MinionUpdateCombat.h"

#include "Enemy/AI/BossAIController.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "Animation/AnimInstance.h"
#include "Enemy/Animation/BossAnimation.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"

#include "Enemy/AI/EnemyTargeting.h"
#include "Enemy/Minion/MinionEnemyCharacter.h"
#include "Enemy/Minion/MinionFormation.h"

//動作を確かめるための幅や待ち時間。
namespace MinionUpdateCombatTuning
{
	//状態を更新する間隔。
	constexpr auto updateDelay = 0.2f;
	//距離の判定に持たせる余裕。
	constexpr auto rangeMargin = 20.f;
	//相手がいない時に使う距離。
	constexpr auto noTargetRange = 99999.0f;
}

//初期設定と必要な部品を用意する。
UMinionUpdateCombat::UMinionUpdateCombat()
{
	NodeName = TEXT("Minion Update Combat");
	Interval = MinionUpdateCombatTuning::updateDelay;
	RandomDeviation = 0.0f;
	bNotifyTick = true;
}

//BTが判断に使う敵と相手の状態を更新する。
void UMinionUpdateCombat::TickNode(UBehaviorTreeComponent& _ownerComp, uint8* _nodeMemory, float _delta)
{
	Super::TickNode(_ownerComp, _nodeMemory, _delta);

	//敵の行動を操作するAI。
	AAIController* aiController = _ownerComp.GetAIOwner();

	//処理の対象となる敵。
	AEnemyCharacterBase* enemy = aiController ? Cast<AEnemyCharacterBase>(aiController->GetPawn()) : nullptr;

	//BTが判断に使う値の保存先。
	UBlackboardComponent* blackboard = _ownerComp.GetBlackboardComponent();
	if (!enemy || !blackboard) { return; }

	//狙っている相手。
	AActor* target = enemy->m_targeting->SelectMinionTarget();

	if (target != enemy->m_combatTarget)
	{

		if (auto* group = enemy->FindComponentByClass<UMinionFormation>())
		{
			group->ReleaseTurn();
		}
	}

	if (!IsValid(target) && enemy->IsActing()) { enemy->CancelAction(); }

	//盾役は移動先より戦闘相手へ盾を向ける。
	const auto* minion = Cast<AMinionEnemyCharacter>(enemy);
	if (minion && minion->m_role == EMinionRole::Shield)
	{
		if (IsValid(target)) { aiController->SetFocus(target); }
		else if (aiController->GetFocusActor() == enemy->m_combatTarget)
		{
			aiController->ClearFocus(EAIFocusPriority::Gameplay);
		}
	}

	enemy->m_combatTarget = target;

	//生きていて戦闘できるか。
	bool alive = enemy->IsCombatActive();

	blackboard->SetValueAsObject(TEXT("TargetActor"), target);

	//集団戦での役割を管理する部品。
	const auto* formation = enemy->FindComponentByClass<UMinionFormation>();

	//攻撃に参加できるか。
	const bool turn = !formation || formation->HasTurn();
	const bool canDecide = turn && enemy->CanDecide();
	blackboard->SetValueAsBool(TEXT("CanDecide"), canDecide);

	//相手を見失ったときは、黒板に範囲外の距離を記録する。
	const bool hasTarget = IsValid(target);
	const float distance = hasTarget ? FVector::Dist2D(enemy->GetActorLocation(), target->GetActorLocation()) : MinionUpdateCombatTuning::noTargetRange;
	blackboard->SetValueAsFloat(TEXT("Distance"), distance);

	//行動できることは確認済み。コンボの予約があればその場を離れない。
	const bool canWalk = canDecide && !enemy->m_stationary && enemy->GetPendingComboId().IsNone();
	const float approachRange = enemy->GetMeleeDistance() + MinionUpdateCombatTuning::rangeMargin;
	const bool shouldMove = canWalk && hasTarget && distance > approachRange;
	blackboard->SetValueAsBool(TEXT("CanMove"), shouldMove);

	if (alive && target && aiController->LineOfSightTo(target)) { enemy->ObserveTarget(target); }
}
