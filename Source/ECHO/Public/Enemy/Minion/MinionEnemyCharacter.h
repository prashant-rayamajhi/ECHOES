#pragma once
#include "CoreMinimal.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "MinionEnemyCharacter.generated.h"
class UMinionFormation;
class UMinionParryResponse;
class UTerraShieldBody;
class USphereComponent;
class UStaticMeshComponent;

//編成の中で担当する役割。
UENUM(BlueprintType)
enum class EMinionRole : uint8
{
	Flexible,
	PlayerHunter,
	Ranged,
	Shield
};

//雑魚敵の攻撃、ひるみ、死亡を管理する。
UCLASS()
class ECHO_API AMinionEnemyCharacter : public AEnemyCharacterBase
{
	GENERATED_BODY()

public:

	//敵の担当。BPごとに決める。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Role")
	EMinionRole m_role = EMinionRole::Flexible;

	//コンボで剣を受けた時に移動する速さ。重い敵では小さくする。
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Hit", meta = (ClampMin = "0", Units = "cm/s"))
	float m_comboPushSpeed = 0.f;

	//打ち上げ技を受けた時の、横に飛ぶ速さの倍率。
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Hit", meta = (ClampMin = "0"))
	float m_comboLaunchScale = 1.f;

	//三段とも当たった時に使う押し戻しの速さの倍率。
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Hit", meta = (ClampMin = "1"))
	float m_comboFinishScale = 4.f;

	//三段とも当たった時に押し戻される時間。
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Hit", meta = (ClampMin = "0.1", Units = "s"))
	float m_comboFinishTime = .48f;

	//登場時に再生するモンタージュ。素材はBPで指定する。
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Animation")
	TObjectPtr<UAnimMontage> m_spawnMontage;

	//盾の形とマテリアルはBPで指定する。
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy|Role")
	TObjectPtr<UStaticMeshComponent> m_shield;

	//盾が近づきすぎた時に、盾役が距離を取る。
	UPROPERTY(EditAnywhere, Category = "Enemy|Shield Guard")
	bool m_keepShieldDistance = false;

	//盾の縁とプレイヤーの体の間に残す幅。
	UPROPERTY(EditAnywhere, Category = "Enemy|Shield Guard", meta = (ClampMin = "0", Units = "cm"))
	float m_shieldGap = 3.f;

	//盾の構えが変わった時に間隔を戻す速さ。
	UPROPERTY(EditAnywhere, Category = "Enemy|Shield Guard", meta = (ClampMin = "0", Units = "cm/s"))
	float m_shieldSpaceSpeed = 900.f;

	//盾を持つ手の骨。
	UPROPERTY(EditAnywhere, Category = "Enemy|Role")
	FName m_shieldSocket;

	//盾を持つ手に元から付いている武器の骨。
	UPROPERTY(EditAnywhere, Category = "Enemy|Role")
	FName m_hiddenShieldWeapon;

	//味方を守る時に再生するガード技。
	UPROPERTY(EditAnywhere, Category = "Enemy|Role")
	FName m_coverGuard;

	//盾を前に構えたまま保つモンタージュ。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Guard")
	TObjectPtr<UAnimMontage> m_shieldStance;

	//盾が体の前に出るまでの時間。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Guard", meta = (ClampMin = "0"))
	float m_shieldRaiseTime = .1f;

	//攻撃が途切れてから盾を下ろすまでの時間。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Guard", meta = (ClampMin = "0"))
	float m_shieldQuietTime = .6f;

	//盾を下ろした後に盾打ちを狙う時間。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Guard", meta = (ClampMin = "0"))
	float m_shieldCounterTime = .9f;

	//盾を下ろした直後の盾打ちの選ばれやすさ。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Guard", meta = (ClampMin = "1"))
	float m_shieldCounterWeight = 1.8f;

	//盾の縁を当てる攻撃。モンタージュと同じ名前をデータに入れる。
	UPROPERTY(EditAnywhere, Category = "Enemy|Role")
	FName m_shieldAttack;

	//盾を突き出した時に届く長さ。
	UPROPERTY(EditAnywhere, Category = "Enemy|Role", meta = (ClampMin = "0", Units = "cm"))
	float m_shieldReach = 100.f;

	//攻撃線を遮れる盾の横幅。高さは盾メッシュに合わせる。
	UPROPERTY(EditAnywhere, Category = "Enemy|Role")
	float m_coverRadius = 66.f;

	//分身を引き付ける技の名前。データアセットで技を作る。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull")
	FName m_pullAction;

	//分身を引き付けられる範囲。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (ClampMin = "0", Units = "cm"))
	float m_pullRange = 700.f;

	//別の階にいる分身を引かないための高さ。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (ClampMin = "0", Units = "cm"))
	float m_pullHeight = 180.f;

	//盾から分身へ直線で引けるか調べる高さ。体の中心からの差。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (Units = "cm"))
	float m_pullTraceHeight = 20.f;

	//引き寄せが壁の角をすり抜けないための経路の半径。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (ClampMin = "1", Units = "cm"))
	float m_pullClearance = 26.f;

	//盾の周囲に残す間合い。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (ClampMin = "0", Units = "cm"))
	float m_pullStop = 200.f;

	//分身を手前へ引く速さの上限。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (ClampMin = "0", Units = "cm/s"))
	float m_pullSpeed = 850.f;

	//引き付けを見せる短い浮き時間。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull", meta = (ClampMin = "0.1", Units = "s"))
	float m_pullAirTime = .45f;

	//盾から出す引き付けのNiagara。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull")
	TObjectPtr<class UNiagaraSystem> m_pullEffect;

	//盾から広がる演出の大きさ。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Shield Pull")
	FVector m_pullFxScale = FVector(.55f);

	//実際に防がれた後、次の攻め方を変える時間。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Tactics", meta = (ClampMin = "0"))
	float m_readTime = 5.f;

	//ガードされたら強攻撃、弾きや回避が来たら通常攻撃を優先する倍率。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Tactics", meta = (ClampMin = "1"))
	float m_readWeight = 2.f;

	//手にも被弾判定を付けるか。大型の敵だけで使う。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hands")
	bool m_handHits = false;

	//左手の判定を付ける骨。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hands")
	FName m_leftBone;

	//右手の判定を付ける骨。
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hands")
	FName m_rightBone;

	//大きな敵の左手を攻撃できる判定。骨と大きさはBPで指定する。
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy|Hands")
	TObjectPtr<USphereComponent> m_leftHand;

	//大きな敵の右手を攻撃できる判定。
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy|Hands")
	TObjectPtr<USphereComponent> m_rightHand;


	//集団戦での役割を管理する部品。
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy")
	TObjectPtr<UMinionFormation> m_formation;

	//受け流された後の隙を管理する部品。
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Enemy")
	TObjectPtr<UMinionParryResponse> m_parry;

	//死亡後に残す時間。
	UPROPERTY(
		EditAnywhere, BlueprintReadOnly, Category = "Enemy|Death", meta = (ClampMin = "0.1"))
	float m_corpseTime = 2.f;

	//ダメージを受けた時のモンタージュ。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Hit")
	TObjectPtr<UAnimMontage> m_hitMontage;

	//被弾の動作を再生する間隔。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Hit", meta = (ClampMin = "0"))
	float m_hitCooldown = 1.f;

	//被弾で攻撃を中断するか。
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Enemy|Hit")
	bool m_interruptAttack = false;

public:
	//コンボが命中した時だけ、体格に合った距離を押し戻す。
	void ReceiveComboPush(const AActor& _attacker, float _launchForce, bool _finishedCombo = false);

	//盾の前で移動を止めるのに必要な間合い。
	float GetShieldStopDist(const AActor& _target) const;

	//盾専用の構えを使うか。
	bool UsesShieldStance() const;

	//盾を構えている間と、下ろし終えるまでを調べる。
	bool IsShieldBusy() const;

	//構えた盾で、今の一撃を受け止められるか。
	bool IsShieldRaised() const;

	//攻撃を受け止めた直後は盾を下ろさない。
	void KeepShield();

	//盾で味方への一撃を止め、盾持ちの崩れを進める。
	bool TryCover(AActor* _attacker, const AEnemyCharacterBase& _ally, bool _heavy);

	//構えている盾を命中演出へ渡す。
	virtual const UStaticMeshComponent* GetGuardShield() const override;

	//盾の引き付け技を検討する。
	void TryShieldPull();

	//雑魚敵の攻撃、ひるみ、死亡を管理する。
	AMinionEnemyCharacter();

	//受け流された後の停止を解除する。
	void FinishParryReaction(UAnimMontage* _montage, float _duration);

	//攻撃を防がれた結果を受け取る。
	virtual void AttackDefended_Implementation(
		AActor* _defender, EDefenseResult _result) override;

public:
	//三段目で大きく押されている間は陣形移動を待つ。
	UFUNCTION(BlueprintPure, Category = "Enemy|Hit")
	bool IsComboFinishing() const { return m_comboFinishing && m_comboPushLeft > 0.f; }

	//モンタージュの発動位置で分身を引き付ける。
	UFUNCTION(BlueprintCallable, Category = "Enemy|Shield Pull")
	void ReleaseShieldPull();

protected:

	//BPの死亡後の表示時間には、薄くなる時間も含む。
	virtual float GetDeathHold() const override;

	//BPで選んだ手の骨へ判定をつなぐ。
	virtual void BeginPlay() override;

	//立ち止まっている盾役も相手を向く。
	virtual void Tick(float _delta) override;

	//現在の状態で選べる攻撃か調べる。
	virtual bool IsActionAllowed(const FEnemyActionData& _action) const override;

	//相手が実際に見せた防御から攻撃の重みを変える。
	virtual float GetActionWeightMultiplier(const FEnemyActionData& _action) const override;

	//通常攻撃をガードされた後に、強い手の候補を増やす。
	virtual float GetSpecialAttackChanceScale() const override;

	//ジャスト回避された相手を覚える。
	virtual void OnPerfectDodge(AActor* _target) override;

	//攻撃終了後の次の行動を準備する。
	virtual void OnAttackFinished() override;

	//行動終了後の状態を整える。
	virtual void OnActionEnded() override;

	//体力がなくなった時の処理を行う。
	virtual void HandleHealthDepleted() override;

	//ダメージを受けた後の反応を行う。
	virtual void OnAcceptedHit(AActor* _attacker) override;

	//受けた攻撃への反撃を予約する。
	virtual void OnAttackReceived(AActor* _attacker) override;

private:
	//ひるんだ方向に、壁をすり抜けないように少しずつ移動する。
	void UpdateComboPush(float _delta);

private:
	//プレイヤーの攻撃で押された方向。
	FVector m_comboPushDirection = FVector::ZeroVector;

	//押し戻しが終わるまでの時間。
	float m_comboPushLeft = 0.f;

	//三段目の押し戻しか。
	bool m_comboFinishing = false;

	//今回の押し戻しにかける時間。
	float m_comboPushDuration = 0.f;


private:
	//正面にいて攻撃を続けている相手を調べる。
	bool IsShieldThreat() const;

	//相手の攻撃に合わせて盾を構え、隙ができたら下ろす。
	void UpdateShield();

	//盾の骨が動いた後で間合いを調べるようにする。
	void SetupShieldBody();

	//構えや被弾で盾が動いた時も、体との間隔を確保する。
	void UpdateShieldBody(float _delta);
	friend class UTerraShieldBody;

private:
	//盾の間合いを更新する部品。
	UPROPERTY(VisibleAnywhere, Category = "Enemy|Shield Guard")
	TObjectPtr<UTerraShieldBody> m_shieldBody;

private:
	//攻撃と移動を止め、盾を構える。
	void RaiseShield();

	//構えを解除し、盾を下ろし切るまで待つ。
	void LowerShield();

private:
	//盾で受け止められるようになる時刻。
	double m_shieldRaisedAt = 0.;

	//最後の攻撃から盾を保つ期限。
	double m_keepShieldUntil = 0.;

	//構えの解除から攻撃へ入れる時刻。
	double m_shieldReleaseUntil = 0.;

private:
	//範囲内で遮られていないプレイヤーの分身を探す。
	TArray<class AGhostCharacter*> FindPullTargets() const;

private:
	//盾の発動位置で効果を見せる。
	UFUNCTION(NetMulticast, Unreliable)
	void ShowShieldPull(FVector _point, FRotator _direction);

private:
	//同じモンタージュで二度引かないための番号。
	int32 m_lastPull = INDEX_NONE;

private:
	//防御した相手と結果を次の選択に使う。
	void RememberDefense(AActor* _defender, EDefenseResult _result);

	//今の相手への判断に、まだ前回の結果を使えるか。
	bool HasDefenseRead() const;

private:
	//次に被弾アニメーションを再生できる時刻。
	double m_nextHit = 0.;

	//最後に防御した相手。
	TWeakObjectPtr<AActor> m_lastDefender;

	//相手が最後に使った防御。
	EDefenseResult m_lastDefense = EDefenseResult::None;

	//前回の防御を次の手に使う期限。
	double m_readUntil = 0.;
};
