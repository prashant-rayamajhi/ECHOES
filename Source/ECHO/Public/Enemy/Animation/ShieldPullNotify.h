#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "ShieldPullNotify.generated.h"

//盾を構えるモンタージュから、分身を引き付ける技を発動する。
UCLASS()
class ECHO_API UShieldPullNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	//盾役に発動するフレームを伝える。
	virtual void Notify(USkeletalMeshComponent* _mesh, UAnimSequenceBase* _animation,
		const FAnimNotifyEventReference& _reference) override;
};
