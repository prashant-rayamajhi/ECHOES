#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyTargeting.generated.h"

class AEnemyCharacterBase;
class AGhostCharacter;

//プレイヤーや分身から、狙う相手を選ぶ。
UCLASS(ClassGroup = (Enemy), meta = (BlueprintSpawnableComponent))
class ECHO_API UEnemyTargeting : public UActorComponent
{
	GENERATED_BODY()

public:
	//狙う相手を選ぶ。
	UFUNCTION(BlueprintCallable, Category = "Enemy|Target")
	AActor* SelectTarget();

	//戦闘の役割を考えて雑魚敵の相手を選ぶ。
	UFUNCTION(BlueprintCallable, Category = "Enemy|Target")
	AActor* SelectMinionTarget();

	//指定された秒数だけ、挑発した相手を優先する。
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy|Target")
	void ApplyTaunt(AActor* _taunter, float _duration);

public:
	//この敵が挑発を受けるか。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_acceptTaunt = true;

	//追跡範囲を出た後も、反撃を覚えておく最短の秒数。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0.1"))
	float m_retaliateTime = 4.f;

	//近接の間合いに加える距離。境目で相手が頻繁に変わるのを防ぐ。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0"))
	float m_retaliateMargin = 35.f;

	//挑発中に雑魚敵が反撃する距離。近接の間合いに掛ける。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "1"))
	float m_tauntRetaliateScale = 2.f;

	//戦闘開始後、壁の向こうのプレイヤーも追う。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_trackPlayer = false;

	//本体が見える時は、分身より本体を優先する。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_preferPlayer = false;

	//一体の分身を担当する敵の上限。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "1", ClampMax = "2"))
	int32 m_cloneLimit = 1;

	//分身に向かわせる敵の割合。本体への圧力を残す。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0", ClampMax = "0.75"))
	float m_cloneRatio = .5f;

	//指定された分身だけを狙う。消えた後にプレイヤーへ切り替えない。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_lockTarget = false;

	//影が担当する分身。消滅後は参照を残さない。
	UPROPERTY(Transient, BlueprintReadWrite, Category = "Enemy|Target")
	TWeakObjectPtr<AActor> m_fixedTarget;

	//分身を優先して狙うか。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_preferClones = true;

	//プレイヤーと戦う担当を維持するか。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_keepPlayerDuel = true;

	//分身も狙うか。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_targetClones = true;

	//相手を探す距離。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0"))
	float m_range = 2500.f;

	//相手を見失ったと判断する距離。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0"))
	float m_giveUpRange = 3500.f;

	//移動経路を確認する間隔。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0.2"))
	float m_pathCheck = 1.f;

	//今の相手を狙い続ける選びやすさ。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0", ClampMax = "1"))
	float m_keepWeight = .75f;

	//遠ざかった相手を追うか。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target")
	bool m_followTarget = false;

	//追跡を続けられる距離。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Target", meta = (ClampMin = "0"))
	float m_chaseRange = 20000.f;

public:
	//攻撃対象にできる相手か調べる。
	bool IsCandidate(AActor* _actor) const;

	//生きていて味方として活動中の分身か調べる。
	static bool IsAvailableClone(const AGhostCharacter* _clone);

	//追跡担当が本体を見ていたら分身に釣られない。
	bool KeepsPlayerTarget(AActor* _target) const;

	//挑発の期限と相手の状態を確認する。
	AActor* GetTauntTarget();

	//本人の攻撃で挑発を解除し、反撃を予約する。
	bool RetaliateAfterHit(AActor* _attacker);

	//挑発か本人への反撃が続いているか。
	bool HasForcedTarget();

	//戦闘のやり直しに合わせて挑発を解除する。
	void ClearTaunt();

private:
	//攻撃中・挑発中・固定相手の優先順を共通にする。
	AActor* PickTarget(bool _minion);

	//距離と視界から相手を選ぶ。
	AActor* PickNearby(AEnemyCharacterBase* _enemy);

	//雑魚敵の担当と反撃を見て相手を選ぶ。
	AActor* PickForFormation(AEnemyCharacterBase* _enemy);

	//反撃の期限内ならプレイヤー本人を返す。
	AActor* GetRetaliationTarget();

	//挑発した相手がまだ有効か調べる。
	AActor* GetLiveTaunter();

	//プレイヤーが近接の間合いにいるか調べる。
	bool IsInRetaliationRange(const AActor& _player) const;

private:
	//挑発した相手。消滅を妨げない参照で持つ。
	TWeakObjectPtr<AActor> m_taunter;

	//挑発が切れる時刻。
	double m_tauntEnd = 0.;

	//本人を狙い返す期限。
	double m_retaliateUntil = 0.;

	//挑発中に攻撃を当てたプレイヤー。
	TWeakObjectPtr<AActor> m_retaliation;
};
