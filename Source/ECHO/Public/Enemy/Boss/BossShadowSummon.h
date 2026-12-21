#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BossShadowSummon.generated.h"

class ABossShadow;
class ABossEnemyCharacter;
class UAnimMontage;
class UNiagaraSystem;

//分身の数に合わせて、連携する影を最大二体呼ぶ。
UCLASS(ClassGroup = (Enemy), meta = (BlueprintSpawnableComponent))
class ECHO_API UBossShadowSummon : public UActorComponent
{
    GENERATED_BODY()

public:
    //Play中に召喚を待っている理由を表示する。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shadow|Debug")
    FName m_spawnState;

    //追撃を待っている理由をPlay中に確認する。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shadow|Debug")
    FName m_echoState;

    //瞬間移動を見送った理由をPlay中に表示する。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shadow|Debug")
    FName m_blinkState;

    //入れ替えに使う短い足運び。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap")
    TObjectPtr<UAnimMontage> m_swapMove;

    //足が床に着く秒数から再生する。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "0"))
    float m_swapStart = 0.f;

    //フェーズ2で、近づく時と危険な時の短い瞬間移動を使う。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink")
    bool m_enableBlink = false;

    //瞬間移動の前後に出す煙。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink")
    TObjectPtr<UNiagaraSystem> m_blinkSmoke;

    //瞬間移動の煙の大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink", meta = (ClampMin = "0"))
    float m_blinkScale = 1.f;

    //この範囲に相手がいる時だけ、瞬間移動で間合いを詰める。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink")
    FVector2D m_blinkRange = FVector2D(470.f, 1050.f);

    //相手がこの速さで離れる時は、突進に加えて瞬間移動も試す。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink", meta = (ClampMin = "0"))
    float m_blinkChaseSpeed = 220.f;

    //急いで逃げる必要がない時に使う退避技。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink")
    FName m_safeRetreat;

    //退避で一度に移動する距離。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Blink", meta = (ClampMin = "100"))
    float m_blinkRetreat = 380.f;

    //同じ戦闘で連続して入れ替わらないための秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "1"))
    float m_swapDelay = 12.f;

    //どのくらい追跡が止まったら脱出するか。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "1"))
    float m_stuckTime = 2.f;

    //このHPの割合以下で、相手の攻撃から離れる。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "0", ClampMax = "1"))
    float m_panicHP = .35f;

    //体勢がこの割合まで減ったら、影と交代して休む。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "0", ClampMax = "1"))
    float m_lowPosture = .4f;

    //退避先で、今よりどれだけ相手から離れるか。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "0", Units = "cm"))
    float m_retreatGain = 60.f;

    //交代して構え直す秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "0"))
    float m_restTime = 1.2f;

    //追跡が詰まったかを調べ始める距離。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boss|Stance", meta = (ClampMin = "0"))
    float m_drawRange = 500.f;

    //攻撃の後、影との連携を待つ秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap", meta = (ClampMin = "0.1"))
    float m_relayWindow = 1.5f;

    //交代後に影が狙う地上攻撃。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Swap")
    FName m_relayAction;

    //フェーズ1でも連携を使うか。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join")
    bool m_phaseOneJoin = true;

    //対象の攻撃一回につき、連携を使う確率。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join", meta = (ClampMin = "0", ClampMax = "1"))
    float m_joinChance = .25f;

    //連携できる攻撃がこの回数続いたら召喚する。0なら抽選だけにする。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join", meta = (ClampMin = "0"))
    int32 m_joinLimit = 0;

    //フェーズ1で影を呼ぶ、近くの分身の数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "1"))
    int32 m_cloneLimit = 2;

    //影を二体に増やす、近くの分身の数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "2"))
    int32 m_twoCloneCount = 5;

    //分身に囲まれた時に選びやすくする攻撃。BPで選ぶ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow")
    TArray<FName> m_crowdMoves;

    //囲まれた時の攻撃の選びやすさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "1"))
    float m_crowdWeight = 1.5f;

    //召喚する影のBP。影自身では未設定にする。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow")
    TSubclassOf<ABossShadow> m_shadowClass;

    //分身を見つける範囲。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "0"))
    float m_range = 3000.f;

    //影を出す本体からの距離。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "100"))
    float m_spawnRange = 250.f;

    //本体の正面を0度として、通常召喚で順番に試す角度。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Placement", meta = (DisplayName = "Spawn Angles (Degrees)"))
    TArray<float> m_spawnAngles = {90.f, -90.f, 135.f, -135.f, 45.f, -45.f, 180.f, 0.f};

    //相手の方向を0度として、交代用の影を出す候補角度。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Placement", meta = (DisplayName = "Escape Angles (Degrees)"))
    TArray<float> m_escapeAngles = {90.f, -90.f, 135.f, -135.f, 180.f, 45.f, -45.f, 0.f};

    //退避する時は、候補全体をこの角度だけ回す。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Placement", meta = (Units = "deg"))
    float m_escapeTurn = 90.f;

    //影の活動時間の最小値。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "1"))
    float m_lifeMin = 30.f;

    //影の活動時間の最大値。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "1"))
    float m_lifeMax = 60.f;

    //別の分身へ影を呼ぶまでの最短間隔。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow", meta = (ClampMin = "0"))
    float m_cooldown = 10.f;

    //分身がいない時にも連携を使うか。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join")
    bool m_enableJoin = true;

    //連携のきっかけにする本体の攻撃。BPで選ぶ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join")
    TArray<FName> m_joinMoves;

    //影が最初に使う攻撃名。影の攻撃データにある名前を入れる。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join")
    FName m_joinAction;

    //影が動き出すまでの間。出現より短くはならない。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join", meta = (ClampMin = "0"))
    float m_joinDelay = 1.f;

    //連携を始めてよい距離。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join", meta = (ClampMin = "0"))
    float m_joinRange = 600.f;

    //次の連携までの待ち時間。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Join", meta = (ClampMin = "1"))
    float m_joinCooldown = 25.f;

    //現在呼び出している影。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shadow")
    TWeakObjectPtr<ABossShadow> m_shadow;

    //分身が多い時に呼ぶ二体目の影。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Shadow")
    TWeakObjectPtr<ABossShadow> m_secondShadow;


    //影の後に本体も使える技。攻撃データと同じ名前を入れる。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Echo")
    TArray<FName> m_echoMoves;

    //影が動いてから本体が続くまでの秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Echo", meta = (ClampMin = "0.2"))
    float m_echoDelay = .6f;

    //本体が動けなければ追撃を取り消すまでの秒数。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Echo", meta = (ClampMin = "0.1"))
    float m_echoWait = 1.f;

    //連携を続けすぎないための間。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shadow|Echo", meta = (ClampMin = "1"))
    float m_echoCooldown = 6.f;

public:
    //一定間隔で分身を確認する。
    UBossShadowSummon();

    //戦闘をやり直す時に影と履歴を片付ける。
    void Reset();

    //持ち替えや入れ替えの動作が終わるまで別の技を待つ。
    bool IsChanging() const;

    //交代する二人は、影が立ち上がるまでその場で待つ。
    bool IsWaitingForSwap(const AActor* _who) const;

    //本体のコンボの切れ目を記録する。
    void PlanAfterAttack();

    //相手が走って離れる時に、安全なら瞬間移動で追う。
    bool TryChaseBlink(ABossEnemyCharacter& _boss, AActor& _target);

    //交代できる位置にいる影だけ、次の一撃を少し待つ。
    bool CanCover(const ABossShadow& _partner) const;

    //次の技を選ぶ時に、影に続く追撃を先に試す。
    bool TryEcho(ABossEnemyCharacter& _boss, double _now);

    //影との短い時間差を保つ間だけ、別の攻撃を待つ。
    bool IsWaitingForEcho() const;

    //近くにいるプレイヤーの分身の数。
    int32 GetCloneCount() const { return m_cloneCount; }

protected:

    //分身とボスの状態に合わせて影を管理する。
    virtual void TickComponent(float _delta, ELevelTick _type, FActorComponentTickFunction* _tick) override;

    //マップを閉じた時にも影を残さない。
    virtual void EndPlay(const EEndPlayReason::Type _reason) override;

private:

    //位置が変わった直後の構えを再生する。
    void PlayArrival(ABossEnemyCharacter& _boss);

    //歩ける床と体が入る空間を同じ条件で調べる。
    bool FindLanding(const ACharacter& _body, const FVector& _near, float _width, const AActor* _other, FVector& _spot) const;

    //攻める時は側面、退く時は安全な後方から影を呼ぶ。
    ABossShadow* SpawnShade(ABossEnemyCharacter& _boss, AActor& _target, bool _escape, bool _retreat, bool _join);

    //交代後に影が戻れる場所を探す。
    bool FindReturn(ABossEnemyCharacter& _boss, ABossShadow& _shadow, const FVector& _arrival, FVector& _spot) const;

    //現在出ている影をフェードアウトする。
    void FadeShadows();

    //壁、相手の攻撃、コンボの順に交代できるか調べる。
    bool TryStep(ABossEnemyCharacter& _boss, double _now);

    //床と移動方向を調べて、短い接近か退避を行う。
    bool TryBlink(ABossEnemyCharacter& _boss, AActor& _target, bool _retreat, double _now);

    //離れた場所に、安全に交代できる影を呼ぶ。
    bool SpawnEscapeShadow(ABossEnemyCharacter& _boss, AActor& _target, bool _panic, bool _stuck, double _now);

private:
    //追撃のきっかけにした影。
    TWeakObjectPtr<ABossShadow> m_echoShadow;

    //同じ一振りを何度も追わないための番号。
    int32 m_echoSerial = INDEX_NONE;

    //次に本体が続ける技。
    FName m_echoAction;

    //影の予告を見せてから本体が動く時刻。
    double m_echoTime = 0.;

    //次の連携を予約できる時刻。
    double m_nextEcho = 0.;

    //連携の抽選が外れた回数。
    int32 m_joinMisses = 0;

    //抽選に通った攻撃中は、安全な床が見つかるまで待つ。
    bool m_joinReady = false;

    //同じ攻撃で何度も連携を抽選しないための番号。
    int32 m_lastJoin = INDEX_NONE;

    //影が姿を現すまで、危機から離れる目的を覚えておく。
    bool m_rescuePanic = false;

    //脱出のために呼んだ影。
    TWeakObjectPtr<ABossShadow> m_reserveShade;

    //間合いを取った後、再び戦う時刻。
    double m_restEnd = 0.;

    //生まれた影を待つ期限。
    double m_rescueEnd = 0.;

    //再び交代できる時刻。
    double m_nextSwap = 0.;

    //追跡中に足が止まった時刻。
    double m_blockedSince = 0.;

    //味方へ次の一撃を渡せる期限。
    double m_relayEnd = 0.;

    //追跡で最後に進んだ場所。
    FVector m_lastPlace = FVector::ZeroVector;

    //いま自分で始めた持ち替えかステップ。
    TWeakObjectPtr<UAnimMontage> m_changeMove;

    //一定間隔で数えた、範囲内の分身。
    int32 m_cloneCount = 0;

    //次に影を呼べる時刻。
    double m_nextTime = 0.;

    //連携の待ち時間で、分身への対抗召喚を止めない。
    double m_nextJoinTime = 0.;
};
