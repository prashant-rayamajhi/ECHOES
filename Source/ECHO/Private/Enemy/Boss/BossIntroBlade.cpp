#include "Enemy/Boss/BossEnemyCharacter.h"

#include "Components/StaticMeshComponent.h"
#include "Enemy/Boss/BossApproach.h"
#include "Enemy/Combat/Combat.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

//柄から切っ先まで刀を表示し、生成の境目に煙と火の粉を置く。
void ABossEnemyCharacter::SetIntroSwordReveal(float _progress)
{
	IntroSwordReveal = FMath::Clamp(_progress, 0.f, 1.f);
	if (HasActorBegunPlay() && !m_intro) { return; }
	if (IntroSwordReveal >= 1.f) { EndIntroBlade(); return; }

	if (!m_introBladeInstance)
	{
		if (!m_introBladeMaterial || GetNetMode() == NM_DedicatedServer) { return; }
		const auto swords = GetComponentsByTag(UStaticMeshComponent::StaticClass(), m_approach->m_swordTag);
		if (swords.IsEmpty()) { return; }
		auto* blade = Cast<UStaticMeshComponent>(swords[0]);
		if (!blade || !blade->GetStaticMesh()) { return; }

		//刀の表示範囲には、メッシュの描画用境界ではなくソケット間の長さを使う。
		const FVector base = blade->GetSocketTransform(m_combat->m_baseSocket, RTS_Component).GetLocation();
		const FVector tip = blade->GetSocketTransform(m_combat->m_tipSocket, RTS_Component).GetLocation();
		const FVector axis = (tip - base).GetSafeNormal();
		if (axis.IsNearlyZero()) { return; }
		m_introBladeStart = base - axis * m_introBladeHiltOffset;
		m_introBladeEnd = tip;

		m_introBladeInstance = UMaterialInstanceDynamic::Create(m_introBladeMaterial, this);
		if (!m_introBladeInstance) { return; }
		m_introBlade = blade;
		m_introBladeInstance->SetVectorParameterValue(TEXT("BladeStart"), FLinearColor(m_introBladeStart));
		m_introBladeInstance->SetVectorParameterValue(TEXT("BladeEnd"), FLinearColor(m_introBladeEnd));
		for (int32 slot = 0; slot < blade->GetNumMaterials(); ++slot)
		{
			m_introBladeSlots.Add(blade->GetMaterial(slot));
			blade->SetMaterial(slot, m_introBladeInstance);
		}
	}

	//刀の向きが変わっても、エフェクトが刀の上を移動する。
	m_introBladeInstance->SetScalarParameterValue(TEXT("FormProgress"), IntroSwordReveal);
	auto* blade = m_introBlade.Get();
	if (!blade) { EndIntroBlade(); return; }
	const FVector front = FMath::Lerp(m_introBladeStart, m_introBladeEnd, IntroSwordReveal);
	if (m_introBladeFx.IsEmpty() && IntroSwordVisible && IntroSwordReveal > 0.f)
	{
		for (auto* system : {m_introBladeSmoke.Get(), m_introBladeEmbers.Get()})
		{
			if (!system) { continue; }
			const FVector scale(m_introBladeFxScale);
			auto* fx = UNiagaraFunctionLibrary::SpawnSystemAttached(system, blade, NAME_None, front,
				FRotator::ZeroRotator, scale, EAttachLocation::KeepRelativeOffset, false, ENCPoolMethod::None);
			if (fx) { m_introBladeFx.Add(fx); }
		}
	}
	for (const auto& fx : m_introBladeFx) { if (fx) { fx->SetRelativeLocation(front); } }
}

//完成またはスキップで、戦闘に使う刀の材質に戻す。
void ABossEnemyCharacter::EndIntroBlade()
{
	for (const auto& fx : m_introBladeFx) { if (fx) { fx->DestroyComponent(); } }
	m_introBladeFx.Reset();
	if (auto* blade = m_introBlade.Get())
	{
		for (int32 slot = 0; slot < m_introBladeSlots.Num(); ++slot)
		{
			blade->SetMaterial(slot, m_introBladeSlots[slot]);
		}
	}
	m_introBladeSlots.Reset();
	m_introBlade.Reset();
	m_introBladeInstance = nullptr;
}

