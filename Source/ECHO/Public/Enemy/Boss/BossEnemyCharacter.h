#pragma once

#include "CoreMinimal.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "Enemy/Boss/BossData.h"
#include "BossEnemyCharacter.generated.h"

class UBossObservation;
class UBossApproach;

class UBossSpacing;
class UBossPosture;
class UEnemyAfterimageTrail;
class UBossShadowSummon;
class UBossCrowd;
class UNiagaraSystem;
class UNiagaraComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USkeletalMeshComponent;
class UStaticMeshComponent;

//登場で一時的に差し替えた鎧のマテリアル。
USTRUCT()
struct FBossIntroMaterial
{
    GENERATED_BODY()

    //登場演出で見た目を変える鎧。
    UPROPERTY(Transient)
    TWeakObjectPtr<USkeletalMeshComponent> m_mesh;

    //演出後に戻す元の素材。
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> m_original;

    //鎧を少しずつ表示する素材。
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> m_reveal;

    //重ね描きは INDEX_NONE で記録する。
    int32 m_slot = INDEX_NONE;
};

//状態の変化をBPや他の処理へ知らせる通知を用意する。
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FBossLifeEvent, EBossPhase, lifePhase);

//ボスの体力と二つの段階を管理する。
UCLASS()
class ECHO_API ABossEnemyCharacter : public AEnemyCharacterBase
{
    GENERATED_BODY()

public:
    //登場演出中は移動と戦闘を止める。
    UFUNCTION(BlueprintCallable, Category = "Boss|Intro")
    void BeginIntro();

    //演出の終了またはスキップ後に戦闘を始める。
    UFUNCTION(BlueprintCallable, Category = "Boss|Intro")
    void EndIntro();

    //刀を表示するか切り替える。
    UFUNCTION(BlueprintCallable, Category = "Boss|Intro")
    void SetIntroSwordVisible(bool _visible);

    //柄から切っ先まで刀を表示する。
    UFUNCTION(BlueprintCallable, Category = "Boss|Intro")
    void SetIntroSwordReveal(float _progress);

    //鎧をどこまで表示するか決める。
    UFUNCTION(BlueprintCallable, Category = "Boss|Intro")
    void SetIntroArmorReveal(float _progress);

public:
    //シーケンサーのキーで右手の刀を出す。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, BlueprintSetter=SetIntroSwordVisible, Category = "Boss|Intro")
    bool IntroSwordVisible = false;

    //柄から切っ先まで、刀ができた割合。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, BlueprintSetter=SetIntroSwordReveal, Category = "Boss|Intro")
    float IntroSwordReveal = 1.f;

    //抜刀中に使う刀のマテリアル。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro|Sword")
    TObjectPtr<UMaterialInterface> m_introBladeMaterial;

    //刀の生成位置で再生する煙と赤い粒子。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro|Sword")
    TObjectPtr<UNiagaraSystem> m_introBladeSmoke;

    //刀が現れる位置に出す火の粉。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro|Sword")
    TObjectPtr<UNiagaraSystem> m_introBladeEmbers;

    //刀の太さに合わせたエフェクトの大きさ。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro|Sword", meta = (ClampMin = "0"))
    float m_introBladeFxScale = .14f;

    //攻撃判定の根元ソケットから、柄尻までの距離。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro|Sword", meta = (ClampMin = "0", Units = "cm"))
    float m_introBladeHiltOffset = 18.f;

    //シーケンサーのキーに合わせて鎧の模様を出す。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, BlueprintSetter=SetIntroArmorReveal, Category = "Boss|Intro")
    float IntroArmorReveal = 1.f;

    //登場時に足元へ出すエフェクト。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro")
    TObjectPtr<UNiagaraSystem> m_introEffect;

    //足元のエフェクトの大きさ。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro", meta = (ClampMin = "0"))
    float m_introEffectScale = 1.f;

    //足元から鎧が形になる時のマテリアル。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro")
    TObjectPtr<UMaterialInterface> m_introShade;

    //ボスが見え始めてから鎧が完成するまでの秒数。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Intro", meta = (ClampMin = "0", Units = "s"))
    float m_introShadeTime = 0.f;

    //ボスの矢の攻撃データ。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics")
    FName m_arrowAction;

    //フェーズ1で二刀の切り札を出せる体力割合。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics", meta = (ClampMin = "0", ClampMax = "1"))
    float m_dualHealth = .68f;

    //攻めが激しい場合に二刀を早めに抜く幅。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics", meta = (ClampMin = "0", ClampMax = "1"))
    float m_dualPressure = .25f;

    //フェーズ1で遠距離へ切り替えられる体力割合。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics", meta = (ClampMin = "0", ClampMax = "1"))
    float m_arrowHealth = .60f;

    //間合いを取り直す退避技。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics")
    FName m_arrowRetreat;

    //遠距離を狙って退避する間隔。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics", meta = (ClampMin = "1"))
    float m_arrowRetreatDelay = 9.f;

    //一刀の時に使う、影の盾での反撃。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Tactics")
    FName m_shieldMove;

    //形、色、大きさをBPで決める影の盾。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss|Tactics")
    TObjectPtr<UStaticMeshComponent> m_tacticShield;

public:
    //登場演出の途中かを返す。
    bool IsInIntro() const { return m_intro; }

    //包囲された時だけ、通常攻撃後の待ち時間を切り上げる。
    bool RequestCrowdPush(FName _action);

    //ボスの体力と二つの段階を管理する。
    ABossEnemyCharacter();

    //戦闘中に必殺技をため、間合いに入ったら使う。
    void UpdateUltimate(float _delta);

    //近くの攻めには盾、離れた敵には矢を検討する。
    void TryTactic(AController* _controller);

    //影の盾を構えている間だけ、盾に火花を出す。
    virtual const UStaticMeshComponent* GetGuardShield() const override;

    //フェーズと観察結果から、二刀を使えるか調べる。
    bool CanUseTwoSwords() const;

private:
    //次に遠距離のために退避してよい時刻。
    double m_nextArrowRetreat = 0.;

public:

    //本番のボスBPで選んだ必殺技。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Ultimate")
    FName m_ultimateAction;

    //満タンになるまでの戦闘時間。
    UPROPERTY(EditDefaultsOnly, Category = "Boss|Ultimate", meta = (ClampMin = "1"))
    float m_chargeSeconds = 24.f;

    //画面に渡す必殺技の割合。
    UPROPERTY(Replicated, BlueprintReadOnly, Category = "Boss|Ultimate")
    float m_ultimateCharge = 0.f;

    //受けるHPダメージの倍率。影は別のBPで調整する。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boss|Health", meta = (ClampMin = "0.1", ClampMax = "2"))
    float m_takenScale = 1.f;

    //体勢が崩れている間に受けるダメージの倍率。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boss|Health", meta = (ClampMin = "1", ClampMax = "2"))
    float m_brokenDamageScale = 1.f;

    //フェーズ2で攻撃を振る速さ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boss|Combat", meta = (ClampMin = "1", ClampMax = "1.5"))
    float m_phaseAttackRate = 1.08f;

    //フェーズ2で二刀の始動技を選ぶ重み。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boss|Combat", meta = (ClampMin = "1"))
    float m_dualWeight = 3.f;

    //分身に囲まれた時に間合いを作る部品。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss")
    TObjectPtr<UBossCrowd> m_crowd;

    //抜刀と接近を管理する部品。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss")
    TObjectPtr<UBossApproach> m_approach;

    //分身への応戦や、本体との連携に使う影を呼ぶ。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss")
    TObjectPtr<UBossShadowSummon> m_summon;

    //HPと別に体勢を管理する部品。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss")
    TObjectPtr<UBossPosture> m_posture;

    //通知の区間でメッシュ形の残像を出す部品。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss")
    TObjectPtr<UEnemyAfterimageTrail> m_afterimage;

    //間合いの調整を行う部品。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss")
    TObjectPtr<UBossSpacing> m_spacing;

    //相手の行動を覚える部品。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss",meta = (DisplayName = "Observation"))
    TObjectPtr<UBossObservation> m_observation;

    //現在のボスのフェーズ。
    UPROPERTY(BlueprintReadOnly, Category = "Boss", meta = (DisplayName = "Life"))
    EBossPhase m_bossPhase = EBossPhase::PhaseOne;

    //フェーズが変わった時の通知。
    UPROPERTY(BlueprintAssignable, Category = "Boss", meta = (DisplayName = "OnLifeChanged"))
    FBossLifeEvent m_onLifeChanged;

public:
    //他の端末にも送る項目を登録する。
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& _props) const override;

    //間合いを取り直しているか返す。
    virtual bool IsRepositioning() const override;

    //被弾した分を体勢ゲージにも伝える。
    virtual float TakeDamage(float _damage, const FDamageEvent& _event, AController* _instigator, AActor* _causer) override;

    //次の戦闘に向けて状態を初期化する。
    virtual void ResetEncounter() override;

    //受け流しなどを選ぶ確率を返す。
    virtual float GetSpecialDefenseChance() const override;

    //相手の攻撃や移動を観察する。
    virtual void ObserveTarget(AActor* _target) override;

    //フェーズに合わせた攻撃の再生速度を返す。
    virtual float GetAttackRate(const FEnemyActionData& _action) const override;

    //強いガードが使えるかを返す。
    virtual bool HasStrongGuard() const override;

    //強いガードで攻撃を防いだ時の処理。
    virtual void OnStrongBlock() override;

public:
    //フェーズに合わせた見た目をBPで切り替える。
    UFUNCTION(BlueprintImplementableEvent, Category = "Boss|Look")
    void PhaseLook(bool _evolved);

    //ボス専用の設定を返す。
    UFUNCTION(BlueprintPure, Category = "Boss")
    UBossData* GetBossData() const;

    //フェーズ切り替え開始をBPへ知らせる。
    UFUNCTION(BlueprintImplementableEvent, Category = "Boss")
    void PhaseTransitionStarted();

    //敵を倒したことをBPへ知らせる。
    UFUNCTION(BlueprintImplementableEvent, Category = "Boss")
    void BossDefeated();

protected:
    //ゲーム開始時に必要な状態を準備する。
    virtual void BeginPlay() override;

    //終了時にタイマーや登録を解除する。
    virtual void EndPlay(const EEndPlayReason::Type _reason) override;

    //体力がなくなった時の処理を行う。
    virtual void HandleHealthDepleted() override;

    //現在の状態で選べる攻撃か調べる。
    virtual bool IsActionAllowed(const FEnemyActionData& _action) const override;

    //状況に合わせて攻撃の選びやすさを返す。
    virtual float GetActionWeightMultiplier(const FEnemyActionData& _action) const override;

    //ダメージを受けた後の反応を行う。
    virtual void OnAcceptedHit(AActor* _attacker) override;

    //行動終了後の状態を整える。
    virtual void RecordMoveResult(FName _move, bool _hit) override;

    //行動の終わりを記録する。
    virtual void OnActionEnded() override;

    //攻撃終了後の次の行動を準備する。
    virtual void OnAttackFinished() override;

private:
    //登場演出の終了待ちか。
    bool m_intro = false;

    //刀の生成が終わるまで預かる表示設定。
    TWeakObjectPtr<UStaticMeshComponent> m_introBlade;

private:
    //刀の見える範囲を変える素材。
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> m_introBladeInstance;

    //刀の各部分に戻す元の素材。
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInterface>> m_introBladeSlots;

    //登場後に消す煙と火の粉。
    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraComponent>> m_introBladeFx;

private:
    //刀が現れ始める位置。
    FVector m_introBladeStart;

    //刀が完成する位置。
    FVector m_introBladeEnd;

private:
    //刀の材質とエフェクトを抜刀前の設定へ戻す。
    void EndIntroBlade();

    //登場の間だけ鎧のマテリアルを差し替える。
    void BeginIntroShade();

    //表示が始まってから、鎧ができた高さを更新する。
    void UpdateIntroShade();

    //鎧と重ね描きの出現率を揃える。
    void ApplyIntroReveal(float _progress);

    //演出終了やスキップで元の鎧に戻す。
    void EndIntroShade();

private:
    //鎧の出現を更新するタイマー。
    FTimerHandle m_introShadeTimer;

    //ボスが見え始めた時刻。
    double m_introFormStart = -1.;

private:
    //演出後に戻す鎧と素材の組み合わせ。
    UPROPERTY(Transient)
    TArray<FBossIntroMaterial> m_introMaterials;

    //登場時の影の濃さを変える素材。
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> m_introShadeInstance;

private:
    //分身の腕や足に移動だけが引っ掛かるのを防ぐ。
    void WatchClone(AActor* _actor);

private:
    //消えた分身のメッシュを移動の除外リストから外す。
    UFUNCTION()
    void ForgetClone(AActor* _actor, EEndPlayReason::Type _reason);

private:
    //新しく出た分身を受け取る登録。
    FDelegateHandle m_spawnHandle;

private:
    //ボスのフェーズを切り替える。
    void SetLife(EBossPhase _newLife);

    //立ち上がりを終えてフェーズ2を開始する。
    void FinishTransition();

private:
    //フェーズ切り替えを終えるタイマー。
    FTimerHandle m_transitionTimer;
};
