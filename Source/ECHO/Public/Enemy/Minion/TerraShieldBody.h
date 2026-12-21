#pragma once

#include "Components/ActorComponent.h"
#include "TerraShieldBody.generated.h"

//盾のアニメーションが反映された後に、プレイヤーとの間隔を整える。
UCLASS()
class ECHO_API UTerraShieldBody : public UActorComponent
{
	GENERATED_BODY()

public:
	//盾役のBPで有効にした時だけ更新する。
	UTerraShieldBody();

protected:
	//盾の最終位置で、体が重なっていないか調べる。
	virtual void TickComponent(float _delta, ELevelTick _tick, FActorComponentTickFunction* _function) override;
};
