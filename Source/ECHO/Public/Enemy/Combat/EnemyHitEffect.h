#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyHitEffect.generated.h"

class UNiagaraSystem;
class UStaticMeshComponent;

//攻撃が当たった場所に効果を出す。
UCLASS(ClassGroup = (Enemy), meta = (BlueprintSpawnableComponent))
class ECHO_API UEnemyHitEffect : public UActorComponent
{
    GENERATED_BODY()

public:
    //攻撃が当たった場所に効果を出す。
    UEnemyHitEffect();

    //体に当たった場所の演出を開始する。
    void PlayHit(AActor* _attacker, const FHitResult* _hit = nullptr);

    //剣で受けた位置に火花を出す。
    void PlayClash(AActor* _attacker, const UStaticMeshComponent* _shield = nullptr);

    //攻撃線に近い盾の表面で命中を見せる。
    void PlayShield(const UStaticMeshComponent& _shield, const FVector& _near, const FVector& _from);

public:
    //相手との位置関係から命中位置を求める。
    UFUNCTION(BlueprintPure, Category = "Enemy|Hit FX")
    bool EstimateContact(AActor* attacker, FVector& point, FVector& normal) const;

    //体への命中エフェクトをBPで表示する。
    UFUNCTION(NetMulticast, Unreliable)
    void ShowHit(FVector point, FVector normal, bool armor = true);

    //剣の火花を全員に見せる。
    UFUNCTION(NetMulticast, Unreliable)
    void ShowClash(FVector _point, FVector _normal);

    //盾の接触位置と向きで金属音と火花を出す。
    UFUNCTION(NetMulticast, Unreliable)
    void ShowShield(FVector _point, FVector _normal);

    //攻撃が相手へ当たった演出を全員に見せる。
    UFUNCTION(NetMulticast, Unreliable)
    void ShowStrike(FVector _point, FVector _normal);

public:
    //鎧で覆われた骨。空なら従来の鎧音を使う。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    TArray<FName> m_armorBones;

    //相手へ命中した時のNiagara。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    TObjectPtr<UNiagaraSystem> m_strikeEffect;

    //相手への命中演出の大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FVector m_strikeScale = FVector(1.f);

    //体力に適用する効果。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    TObjectPtr<UNiagaraSystem> m_effect;

    //表示する大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FVector m_scale = FVector(.2f);

    //剣で受けた時のNiagara。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    TObjectPtr<UNiagaraSystem> m_clashEffect;

    //火花の大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FVector m_clashScale = FVector(1.f);

    //盾で受けた時のNiagaraと大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    TObjectPtr<UNiagaraSystem> m_shieldEffect;

    //盾の火花の大きさ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FVector m_shieldScale = FVector(1.f);

    //波紋を表示する盾の部品タグ。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FName m_rippleShieldTag;

    //弾の出現位置のずらし量。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    float m_offset = 2.f;

    //剣の根元のソケット名。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FName m_base = TEXT("BladeBase");

    //剣先のソケット名。
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Enemy|Hit FX")
    FName m_tip = TEXT("BladeTip");

private:
    //命中した表面と、そこを覆う骨を一緒に調べる。
    bool FindContact(AActor* _attacker, FVector& _point, FVector& _normal, FName& _bone) const;

    //表示中の刀から近い点を探す。刀がなければ元の位置を使う。
    void FindBladePoint(AActor* _owner, const FVector& _near, FVector& _point) const;
};
