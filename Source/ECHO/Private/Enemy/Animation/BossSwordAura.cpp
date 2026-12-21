#include "Enemy/Animation/BossSwordAura.h"
#include "Enemy/Animation/BossExcaliburHit.h"
#include "Enemy/Combat/Combat.h"
#include "Enemy/Boss/BossApproach.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimNotifyLibrary.h"
#include "Components/SkeletalMeshComponent.h"

//ボスの剣に、通知で選んだ見た目をつける。
void UBossSwordAura::NotifyBegin(USkeletalMeshComponent* _mesh, UAnimSequenceBase* _anim, float _duration, const FAnimNotifyEventReference&)
{
	auto* owner = _mesh ? _mesh->GetOwner() : nullptr;
	auto* combat = owner ? owner->FindComponentByClass<UCombat>() : nullptr;
	if (!combat) { return; }

	//生成が始まるフレームで、手にある刀を表示する。
	if (m_formBlade)
	{
		auto* approach = owner->FindComponentByClass<UBossApproach>();
		if (approach) { approach->ShowSword(); }
	}
	//登場シーンの再生速度を含めて、生成に使える秒数を求める。
	const float rate = _anim ? FMath::Abs(_anim->RateScale) : 1.f;
	const float formTime = m_formBlade ? _duration / FMath::Max(rate, UE_SMALL_NUMBER) : 0.f;
	combat->BeginBladeAura(m_material, m_mist, m_scale, formTime);

	//エクスカリバーだけ、命中通知から光の長さを決める。
	if (_anim && !m_formBlade)
	{
		for (const auto& event : _anim->Notifies)
		{
			const auto* hit = Cast<UBossExcaliburHit>(event.Notify);
			if (!hit) { continue; }
			combat->SetAuraRange(hit->GetBladeRange());
			break;
		}
	}

	combat->SetBladeGlow(m_width.X, m_glow.X);
}

//溜めの前後で光が急に変わらないようにする。
void UBossSwordAura::NotifyTick(USkeletalMeshComponent* _mesh, UAnimSequenceBase*, float, const FAnimNotifyEventReference& _event)
{
	auto* owner = _mesh ? _mesh->GetOwner() : nullptr;
	auto* combat = owner ? owner->FindComponentByClass<UCombat>() : nullptr;
	if (!combat) { return; }

	const float time = UAnimNotifyLibrary::GetCurrentAnimationNotifyStateTime(_event);
	const float charge = FMath::SmoothStep(0.f, FMath::Max(m_chargeTime, UE_SMALL_NUMBER), time);
	const float width = FMath::Lerp(m_width.X, m_width.Y, charge);
	const float glow = FMath::Lerp(m_glow.X, m_glow.Y, charge);
	combat->SetBladeGlow(width, glow, charge);

	//シーケンサーで通知が続いている間だけ刀身を伸ばす。
	if (m_formBlade) { combat->UpdateBladeForm(); }
}

//中断した場合もオーラを消す。
void UBossSwordAura::NotifyEnd(USkeletalMeshComponent* _mesh, UAnimSequenceBase*, const FAnimNotifyEventReference&)
{
	auto* owner = _mesh ? _mesh->GetOwner() : nullptr;
	auto* combat = owner ? owner->FindComponentByClass<UCombat>() : nullptr;
	if (combat) { combat->EndBladeAura(); }
}
