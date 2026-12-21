#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MinionCombatDirector.generated.h"
class UMinionFormation;
class AEnemyCharacterBase;

//同じ相手を狙う敵の攻撃人数を決める。
UCLASS()
class ECHO_API UMinionCombatDirector : public UWorldSubsystem
{
    GENERATED_BODY()

public:

    //近くの味方と分身担当の数から、追加で分身へ向かえるか調べる。
    bool CanAssignClone(AActor* _enemy, AActor* _player, AActor* _clone, float _range, float _ratio, int32 _limit) const;

    //集団戦を管理する対象に敵を登録する。
    void Register(UMinionFormation* _member);

    //集団戦を管理する対象から敵を外す。
    void Unregister(UMinionFormation* _member);

    //集団の攻撃役と待機役を更新する。
    void Update();

    //他の敵の位置や移動先と重ならないか調べる。
    bool IsOrbitPointClear(const UMinionFormation& _member, const FVector& _point) const;

    //仲間が攻めている間合いに、同じ側から入り込まないようにする。
    bool HasAttackRoom(const UMinionFormation& _member, const AActor& _target) const;

    //攻撃線に入っている盾役が、その一撃を引き受けられるか調べる。
    bool TryCover(AActor* _attacker, const AEnemyCharacterBase& _ally, bool _heavy);

    //同じ相手と戦っている、盾で守れる範囲の味方を探す。
    AEnemyCharacterBase* FindCoverAlly(const AEnemyCharacterBase& _shield, AActor* _target, float _range) const;

    //プレイヤーと戦う担当の敵を返す。
    AActor* GetPlayerGuard(AActor* _player);

    //プレイヤーと戦う担当を解除する。
    void ClearPlayerGuard(UMinionFormation* _member);

    //同じ相手へ攻撃が重ならない待ち時間を設ける。
    void PauseTarget(AActor* _target, float _duration);

private:

    //プレイヤーとの戦闘を担当する敵。
    TWeakObjectPtr<UMinionFormation> m_playerGuard;

    //戦闘担当を次に確認する時刻。
    double m_guardCheck = 0.;

    //集団戦に参加している敵。
    TArray<TWeakObjectPtr<UMinionFormation>> m_members;

    //次に集団の役割を更新する時刻。
    double m_nextUpdate = 0.;

    //相手ごとの攻撃待ち時間。
    TMap<TWeakObjectPtr<AActor>, double> m_pauses;

    //相手ごとの攻撃担当。
    TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<UMinionFormation>> m_duelists;
};
