#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "BossExcaliburHit.generated.h"

//剣の斬撃と床を走る衝撃を、振り抜きのフレームに当てる。
UCLASS(meta = (DisplayName = "Boss Excalibur Hit"))
class ECHO_API UBossExcaliburHit : public UAnimNotify
{
	GENERATED_BODY()

public:
	//溜めの光と攻撃で同じ長さを使う。
	float GetBladeRange() const { return m_bladeRange; }

	//剣と地面で重なったダメージを一度に渡す。
	virtual void Notify(USkeletalMeshComponent* _mesh, UAnimSequenceBase* _anim, const FAnimNotifyEventReference& _event) override;

private:
	//斬撃の奥行き。
	UPROPERTY(EditAnywhere, Category = "Blade", meta = (ClampMin = "0", Units = "cm"))
	float m_bladeRange = 950.f;

	//正面から斬撃の端までの角度。
	UPROPERTY(EditAnywhere, Category = "Blade", meta = (ClampMin = "0", ClampMax = "180"))
	float m_bladeAngle = 44.f;

	//斬撃が届く上下の幅。
	UPROPERTY(EditAnywhere, Category = "Blade", meta = (ClampMin = "0", Units = "cm"))
	float m_bladeHeight = 150.f;

	//地面の衝撃が届く半径。
	UPROPERTY(EditAnywhere, Category = "Wave", meta = (ClampMin = "0", Units = "cm"))
	float m_waveRange = 720.f;

	//床の高低差がこの幅に収まる相手に当てる。
	UPROPERTY(EditAnywhere, Category = "Wave", meta = (ClampMin = "0", Units = "cm"))
	float m_waveHeight = 100.f;

	//地面だけに当たった時に受ける、技のダメージに対する倍率。
	UPROPERTY(EditAnywhere, Category = "Wave", meta = (ClampMin = "0"))
	float m_waveDamage = .4f;
};
