#pragma once

#include "CoreMinimal.h"
#include "Enemy/Boss/BossEnemyCharacter.h"
#include "BossShadow.generated.h"

class UMeshComponent;
class UNiagaraSystem;
class UNiagaraComponent;

//分身との戦闘、または本体との一度の連携を行う影。
UCLASS()
class ECHO_API ABossShadow : public ABossEnemyCharacter
{
    GENERATED_BODY()

public:

    //影の周りに煙を出す部品を用意する。
    ABossShadow();

    //生成直後に相手と活動時間を決める。
    void Setup(AActor* _target, float _life);

    //本体の攻撃に続く、一度だけの連携を始める。
    void StartJoin(FName _action, float _delay, float _range);

    //攻撃を止めて影を消し始める。
    void FadeOut();

    //入れ替えの前後に足元で煙を出す。
    void PlaySmoke();

    //指定した場所の床に影の煙を出す。
    void PlaySmokeAt(const FVector& _place);

    //本体を待っている影も、出現が終われば交代できる。
    bool CanRelay() const;

    //次に動ける瞬間、交代位置から一撃を返す。
    void RelayStrike(FName _action);

    //出現中と消滅中は移動や攻撃を待たせる。
    virtual bool IsRepositioning() const override;

    //出現と消滅の見た目を更新する。
    virtual void Tick(float _delta) override;

public:
    //AIが操作を始めた後も、弾を通す相手を区別する。
    TWeakObjectPtr<ABossEnemyCharacter> m_summoner;

public:

    //本体の振り終わりから影が攻めるまでの秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Combat", meta = (ClampMin = "0"))
    float m_followGap = .25f;

    //本体と同じ攻撃を続ける時の選びやすさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Combat", meta = (ClampMin = "0", ClampMax = "1"))
    float m_sameMoveWeight = .35f;

    //体から漏れる煙。使用するNiagaraはBPで選ぶ。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shadow|FX")
    TObjectPtr<UNiagaraComponent> m_aura;

    //出現と消滅で共通に使う、地面の煙。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|FX")
    TObjectPtr<UNiagaraSystem> m_smoke;

    //地面に開く煙の輪。素材はBPで選ぶ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|FX")
    TObjectPtr<UNiagaraSystem> m_gate;

    //地面へ広がる煙の大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|FX")
    FVector m_smokeScale = FVector::OneVector;

    //空中から消える時も地面を探す距離。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|FX", meta = (ClampMin = "1"))
    float m_floorDepth = 2000.f;

    //煙が床に埋まらないよう浮かせる高さ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|FX", meta = (ClampMin = "0"))
    float m_floorOffset = 6.f;

    //マテリアルの出現率を変える名前。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Look")
    FName m_fadeParam = TEXT("ShadowFade");

    //煙が広がってから姿を見せるまでの秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Look", meta = (ClampMin = "0"))
    float m_showDelay = 0.f;

    //地面から姿を現す時間。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Look", meta = (ClampMin = "0.1"))
    float m_riseTime = 1.f;

    //消えていく時間。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Look", meta = (ClampMin = "0.1"))
    float m_fadeTime = .6f;

    //近づけない時などに連携を打ち切る時間。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Combat", meta = (ClampMin = "1"))
    float m_joinLimit = 12.f;

    //遠い相手に近づけない影を消すまでの秒数。
    UPROPERTY(EditDefaultsOnly, Category = "Shadow|Combat", meta = (ClampMin = "1", Units = "s"))
    float m_stallLimit = 4.5f;

    //コンボ終了後に追加する待ち時間の最小値。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Combat", meta = (ClampMin = "0"))
    float m_waitMin = .2f;

    //コンボ終了後に追加する待ち時間の最大値。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Combat", meta = (ClampMin = "0"))
    float m_waitMax = .8f;

protected:

    //本体用のHP表示と召喚を開始前に無効にする。
    virtual void PostInitializeComponents() override;

    //影の戦闘と出現の演出を始める。
    virtual void BeginPlay() override;

    //影には第二のHPを与えず消滅させる。
    virtual void HandleHealthDepleted() override;

    //本体のフェーズ2と同じ候補から選ぶ。
    virtual bool IsActionAllowed(const FEnemyActionData& _action) const override;

    //影の攻撃は観察補正なしで抽選する。
    virtual float GetActionWeightMultiplier(const FEnemyActionData& _action) const override;

    //コンボの後に短いランダムな間を入れる。
    virtual void OnAttackFinished() override;

    //中断された場合も連携を終えて片付ける。
    virtual void OnActionEnded() override;

private:

    //本体が振り終わるまで次の攻撃を待つ時刻。
    double m_followTime = 0.;

    //時間差を付けた本体の攻撃番号。
    int32 m_followSerial = INDEX_NONE;

    //遠くに相手がいるのに動けていない時間。
    float m_stallTime = 0.f;

private:
    //移動が止まった影を片付ける。
    void CheckStall(const AActor& _target, float _delta);

private:
    //本体から渡された追撃を出せる期限。
    double m_strikeEnd = 0.;
    FName m_strikeId;

    //次にプレイヤーの分身を探す時刻。
    double m_nextSearch = 0.;

private:
    //分身を探し直す間隔。影BPで調整する。
    UPROPERTY(EditDefaultsOnly, Category = "Shadow|Combat", meta = (ClampMin = "0.05", Units = "s"))
    float m_searchDelay = .2f;

private:
    //活動中のプレイヤーの分身を探す。
    AActor* FindClone() const;

private:

    //BPで出現と消滅に合わせて薄くする部品。
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMeshComponent>> m_fadeMeshes;

private:
    //最後に表示した濃さ。同じ値なら更新を省く。
    float m_lastFade = -1.f;

private:
    //影の濃さを更新する。
    void SetFade(float _amount);

private:

    //連携で最初に使う攻撃。未設定なら既存の候補から選ぶ。
    FName m_joinAction;

    //連携中だけ指定した攻撃で開始する。
    bool m_join = false;

    //連携のコンボを終えたか。
    bool m_joinDone = false;

    //攻撃を始めてよい時刻。
    float m_joinDelay = 0.f;

    //分身を探す距離。
    float m_cloneRange = 0.f;

    //生成されてからの時間。
    float m_age = 0.f;

    //消えるまでの活動時間。
    float m_life = 45.f;

    //消え始めてからの時間。
    float m_fadeAge = 0.f;

    //出現途中で倒されても、今の濃さからつなぐ。
    float m_fadeFrom = 0.f;

    //消滅を開始したか。
    bool m_fading = false;
};
