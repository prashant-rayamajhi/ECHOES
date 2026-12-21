#include "Enemy/Boss/BossEnemyCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"

namespace
{
	//鎧ができる高さを滑らかに更新する間隔。
	constexpr float formStep = 1.f / 60.f;
}

//武器を除き、鎧を登場用のマテリアルに置き換える。
void ABossEnemyCharacter::BeginIntroShade()
{
	if ((HasActorBegunPlay() && !m_intro) || !m_introShade) { return; }
	if (GetNetMode() == NM_DedicatedServer) { return; }
	EndIntroShade();
	m_introShadeInstance = UMaterialInstanceDynamic::Create(m_introShade, this);
	if (!m_introShadeInstance) { return; }

	//全ての鎧で、足元と頭までの高さを揃える。
	const float halfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float floor = GetActorLocation().Z - halfHeight;
	m_introShadeInstance->SetScalarParameterValue(TEXT("BodyFloor"), floor);
	m_introShadeInstance->SetScalarParameterValue(TEXT("BodyHeight"), halfHeight * 2.f);
	m_introShadeInstance->SetScalarParameterValue(TEXT("FormProgress"), 0.f);

	TInlineComponentArray<USkeletalMeshComponent*> meshes(this);
	for (auto* mesh : meshes)
	{
		if (!mesh->GetSkeletalMeshAsset()) { continue; }

		//鎧と重ね描きに、同じ足元と高さを渡す。
		auto* overlay = mesh->GetOverlayMaterial();
		float reveal = 0.f;
		if (overlay && overlay->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SpawnReveal")), reveal))
		{
			auto* fade = UMaterialInstanceDynamic::Create(overlay, this);
			if (fade)
			{
				m_introMaterials.Add({mesh, overlay, fade, INDEX_NONE});
				fade->SetScalarParameterValue(TEXT("BodyFloor"), floor);
				fade->SetScalarParameterValue(TEXT("BodyHeight"), halfHeight * 2.f);
				mesh->SetOverlayMaterial(fade);
			}
		}
		for (int32 slot = 0; slot < mesh->GetNumMaterials(); ++slot)
		{
			auto* original = mesh->GetMaterial(slot);
			m_introMaterials.Add({mesh, original, nullptr, slot});
			mesh->SetMaterial(slot, m_introShadeInstance);
		}
	}
	ApplyIntroReveal(0.f);
	//煙が動き出すカットシーンと同じ時刻を使う。
	if (m_intro && m_introShadeTime > 0.f)
	{
		m_introFormStart = GetWorld()->GetTimeSeconds();
		GetWorldTimerManager().SetTimer(m_introShadeTimer, this, &ABossEnemyCharacter::UpdateIntroShade, formStep, true);
	}
}

//シーケンサーの値を使う時は、時計による更新を止める。
void ABossEnemyCharacter::SetIntroArmorReveal(float _progress)
{
	IntroArmorReveal = FMath::Clamp(_progress, 0.f, 1.f);
	if (HasActorBegunPlay() && !m_intro) { return; }
	if (!m_introShadeInstance && IntroArmorReveal < 1.f) { BeginIntroShade(); }
	if (GetWorld()) { GetWorldTimerManager().ClearTimer(m_introShadeTimer); }
	ApplyIntroReveal(IntroArmorReveal);
	if (IntroArmorReveal >= 1.f) { EndIntroShade(); }
}

//鎧ごとの材質を保って、同じ割合で表示する。
void ABossEnemyCharacter::ApplyIntroReveal(float _progress)
{
	if (m_introShadeInstance) { m_introShadeInstance->SetScalarParameterValue(TEXT("FormProgress"), _progress); }
	for (const auto& saved : m_introMaterials)
	{
		if (saved.m_reveal) { saved.m_reveal->SetScalarParameterValue(TEXT("SpawnReveal"), _progress); }
	}
}

//最初のフレームから数え、煙が消える所で鎧を完成させる。
void ABossEnemyCharacter::UpdateIntroShade()
{
	if (IsHidden()) { return; }
	const double now = GetWorld()->GetTimeSeconds();

	const float progress = FMath::Clamp(static_cast<float>((now - m_introFormStart) / m_introShadeTime), 0.f, 1.f);
	ApplyIntroReveal(progress);
	if (progress >= 1.f) { EndIntroShade(); }
}

//完成済みの鎧に戻し、生成用の透過を残さない。
void ABossEnemyCharacter::EndIntroShade()
{
	if (GetWorld()) { GetWorldTimerManager().ClearTimer(m_introShadeTimer); }
	m_introFormStart = -1.;
	for (const auto& saved : m_introMaterials)
	{
		auto* mesh = saved.m_mesh.Get();
		if (!mesh) { continue; }
		if (saved.m_slot == INDEX_NONE)
		{
			if (mesh->GetOverlayMaterial() == saved.m_reveal) { mesh->SetOverlayMaterial(saved.m_original); }
		}
		else if (mesh->GetMaterial(saved.m_slot) == m_introShadeInstance)
		{
			//差し替え中に止まっていた元の出現マテリアルを完成させる。
			if (auto* original = Cast<UMaterialInstanceDynamic>(saved.m_original))
			{
				original->SetScalarParameterValue(TEXT("SpawnReveal"), 1.f);
			}
			mesh->SetMaterial(saved.m_slot, saved.m_original);
		}
	}
	m_introMaterials.Reset();
	m_introShadeInstance = nullptr;
}
