#include "Enemy/Combat/EnemyBomb.h"
#include "Enemy/Boss/BossShadow.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Enemy/Audio/EnemyAudio.h"
#include "Enemy/Combat/Combat.h"
#include "Enemy/Core/EnemyCharacterBase.h"
#include "Enemy/AI/EnemyTargeting.h"
#include "Enemy/Combat/EnemyHitEffect.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "Player/CombatComponent.h"

#include "TimerManager.h"
#include "Engine/World.h"

namespace EnemyBombLimits
{
	//弾が地面に触れたときの摩擦。
	constexpr float friction = .5f;
}


//動作を確かめるための幅や待ち時間。
namespace EnemyBombTuning
{
	//弾の当たり判定の半径。
	constexpr auto ballRadius = 14.f;

	//着地した弾の跳ね返りの強さ。
	constexpr auto bounceRatio = .15f;

	//生成した弾を残す時間。
	constexpr auto lifeTime = 8.f;

	//爆発までの待ち時間の下限。
	constexpr auto minFuse = .3f;

	//命中位置から演出をずらす距離。
	constexpr auto hitOffset = 2.f;
}

//初期設定と必要な部品を用意する。
AEnemyBomb::AEnemyBomb()
{
	bReplicates = true;
	SetReplicateMovement(true);
	m_collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	SetRootComponent(m_collision);
	m_collision->InitSphereRadius(EnemyBombTuning::ballRadius);
	m_collision->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	m_collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	m_mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Stone"));
	m_mesh->SetupAttachment(m_collision);
	m_mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	m_move = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Flight"));
	m_move->ProjectileGravityScale = 1.f;
	m_move->bRotationFollowsVelocity = true;
	m_move->bShouldBounce = true;
	m_move->Bounciness = EnemyBombTuning::bounceRatio;
	m_move->Friction = EnemyBombLimits::friction;
	m_move->BounceVelocityStopSimulatingThreshold = 0.f;
	m_move->bForceSubStepping = true;
	m_move->OnProjectileBounce.AddDynamic(this, &AEnemyBomb::Landed);
	m_move->OnProjectileStop.AddDynamic(this, &AEnemyBomb::Stopped);
	InitialLifeSpan = EnemyBombTuning::lifeTime;
}

//ゲーム開始時に必要な状態を準備する。
void AEnemyBomb::BeginPlay()
{
	Super::BeginPlay();
	if(GetOwner()) m_collision->IgnoreActorWhenMoving(GetOwner(), true);
	if(m_explodeOnHit) { m_collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block); }

	//本体と同じ召喚主の影は弾を通す。
	auto* boss = Cast<ABossEnemyCharacter>(GetOwner());
	if(!boss || !m_directShot) { return; }
	if(auto* shadow = Cast<ABossShadow>(boss)) { boss = shadow->m_summoner.Get(); }
	if(!boss) { return; }

	m_collision->IgnoreActorWhenMoving(boss, true);
	for (TActorIterator<ABossShadow> shadow(GetWorld()); shadow; ++shadow)
	{
		if(shadow->m_summoner.Get() == boss) { m_collision->IgnoreActorWhenMoving(*shadow, true); }
	}
}

//弾の飛ぶ方向と速さを設定する。
void AEnemyBomb::Launch(AEnemyCharacterBase* _source, AActor* _target, FVector _velocity,
	float _damage, bool _unblockable)
{
	m_source = _source;
	m_dodgeWindow = _source ? _source->GetDefenseWindow(EDefenseResult::PerfectDodge) : 0.f;
	m_target = _target;
	if(m_directShot && IsValid(_target))
	{
		//プレイヤーや分身の専用コリジョンにも矢を当てる。
		const auto* root = Cast<UPrimitiveComponent>(_target->GetRootComponent());
		if(root) { m_collision->SetCollisionResponseToChannel(root->GetCollisionObjectType(), ECR_Block); }
	}
	m_damage = FMath::Max(0.f, _damage);
	m_unblockable = _unblockable;
	m_move->Velocity = _velocity;

	//モンタージュから矢を出した瞬間に演出を合わせる。
	if(HasAuthority() && m_directShot && m_arrowRelease)
	{
		ShowArrowRelease(GetActorLocation(), _velocity.Rotation());
	}
}

//弾が触れた場所で着弾処理を行う。
void AEnemyBomb::Landed(const FHitResult& _hit, const FVector& _velocity)
{
	//同じ弾で着弾処理を二度行わないようにする。
	if(!HasAuthority() || m_armed || _hit.GetActor() == GetOwner()) { return; }
	if(!m_explodeOnHit && _hit.ImpactNormal.Z < m_floorNormal) { return; }

	m_armed = true;

	//着弾した弾の移動と接触判定を止める。
	m_move->StopMovementImmediately();
	m_move->Deactivate();
	m_collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	//攻撃が当たった位置。
	const FVector hitPoint = _hit.bStartPenetrating ? GetActorLocation() : FVector(_hit.ImpactPoint);
	m_groundPoint = hitPoint + _hit.ImpactNormal * EnemyBombTuning::hitOffset;
	m_groundNormal = _hit.ImpactNormal;

	//矢は地面や壁で止まり、爆風を発生させない。
	if(m_directShot)
	{
		auto* source = m_source.Get();
		m_target = source && source->m_targeting->IsCandidate(_hit.GetActor()) ? _hit.GetActor() : nullptr;
		Explode();
		return;
	}

	//即時爆発の設定なら、待ち時間を挟まず爆発する。
	if(m_explodeOnHit)
	{
		Explode();
		return;
	}

	//BPの着地点予告を出してから爆発を待つ。
	Armed();
	GetWorldTimerManager().SetTimer(m_timer, this, &AEnemyBomb::Explode, FMath::Max(EnemyBombTuning::minFuse, m_fuse), false);
}

//弾の移動が止まった時に着弾処理を行う。
void AEnemyBomb::Stopped(const FHitResult& _hit)
{
	Landed(_hit, FVector::ZeroVector);
}

//爆発のダメージと演出を発生させる。
void AEnemyBomb::Explode()
{
	//同じ弾で着弾処理を二度行わないようにする。
	if(!HasAuthority() || !m_armed) { return; }

	//基準となる位置。
	const FVector point = m_groundPoint;

	//狙っている相手。
	auto* target = m_target.Get();
	auto* source = m_source.Get();
	bool damaged = false;
	const bool perfect = IsValid(target) && source && source->m_combat &&
		source->m_combat->DodgedBlast(target, point, m_radius, m_dodgeWindow);
	if(perfect && target->GetClass()->ImplementsInterface(UEBDefenseFeedback::StaticClass()))
	{
		IEBDefenseFeedback::Execute_AttackDefended(target, source, EDefenseResult::PerfectDodge);
	}
	const bool inRange = IsValid(target) && (m_directShot ||
		FVector::DistSquared(point, target->GetActorLocation()) <= FMath::Square(FMath::Max(1.f, m_radius)));
	if(!perfect && inRange && target->CanBeDamaged())
	{

		//進行方向の障害物の情報。
		FHitResult wall;

		//生成や当たり判定に使う設定。
		FCollisionQueryParams params(SCENE_QUERY_STAT(EnemyBomb), false, this);
		if(source) { params.AddIgnoredActor(source); }

		//爆発と相手の間に障害物があるか。
		//直撃弾は最初に触れた相手が確定済み。爆風だけ壁を調べる。
		const bool blocked = !m_directShot && GetWorld()->LineTraceSingleByChannel(
			wall, point, target->GetActorLocation(), ECC_Visibility, params) && wall.GetActor() != target;

		//相手の回避状態を調べる部品。
		const auto* combat = target->FindComponentByClass<UCombatComponent>();

		//回避できたかを確認する値。
		const bool dodge = combat && combat->IsDodging();

		//相手が攻撃を防いだ方法。
		const EDefenseResult defense = source ? source->ResolveTargetDefense(target) : EDefenseResult::None;

		//相手が攻撃を防いだか。
		const bool defended = defense == EDefenseResult::PerfectDodge || (!m_unblockable && defense != EDefenseResult::None);

		//障害物や有効な防御がない相手だけにダメージを与える。
		if(!blocked && !dodge && !defended)
		{
			if(source && m_unblockable && defense == EDefenseResult::Guard)
			{
				source->TargetGuardBroken(target);
			}

			//爆発を起こした敵と、この弾を防げるかをダメージに渡す。
			auto* controller = source ? source->GetController() : nullptr;
			const auto damageType = m_unblockable ? UEBUnblockableDamageType::StaticClass() : UEBCombatDamageType::StaticClass();
			const float damage = UGameplayStatics::ApplyDamage(target, m_damage, controller, source, damageType);
			damaged = damage > 0.f;
			if(damaged && m_directShot && source)
			{
				//直撃してダメージを受けた本人だけ軽く揺らす。
				auto* pawn = Cast<APawn>(target);
				auto* player = pawn ? Cast<APlayerController>(pawn->GetController()) : nullptr;
				if(player && m_cameraShake && m_hitShakeScale > 0.f)
				{
					player->ClientStartCameraShake(m_cameraShake, m_hitShakeScale);
				}

				if(m_arrowHit && source->m_audio) { source->m_audio->Play(EEnemySound::Hit, point); }
				if(!m_arrowHit && source->m_hitFx) { source->m_hitFx->ShowStrike(point, m_groundNormal); }
			}
		}
	}

	//爆発の見た目を出して弾を片付ける。
	if(!m_directShot && source && source->m_audio) { source->m_audio->Play(EEnemySound::Blast, point); }
	if(m_directShot) { ShowArrowImpact(point, m_groundNormal, damaged); }
	else { ShowExplosion(point); }
	if(m_debugHit)
	{
		UE_LOG(LogTemp, Display, TEXT("EnemyBomb Burst %s time=%.3f"), *GetName(), GetWorld()->GetTimeSeconds());
	}
	Destroy();
}

//着弾位置で爆発の見た目を再生する。
void AEnemyBomb::ShowExplosion_Implementation(FVector _point)
{
	if(GetNetMode() != NM_DedicatedServer) { BurstAt(_point); }
}

//矢を出した場所だけに短い光を出す。
void AEnemyBomb::ShowArrowRelease_Implementation(FVector _point, FRotator _direction)
{
	if(!m_arrowRelease || GetNetMode() == NM_DedicatedServer) { return; }

	UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, m_arrowRelease, _point, _direction, m_releaseScale);
}

//ダメージが入った時と矢が遮られた時で効果を変える。
void AEnemyBomb::ShowArrowImpact_Implementation(FVector _point, FVector _normal, bool _damaged)
{
	if(GetNetMode() == NM_DedicatedServer) { return; }

	auto* effect = _damaged ? m_arrowHit.Get() : m_explosion.Get();
	if(!effect) { return; }

	auto* burst = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, effect, _point, _normal.Rotation(), m_fxScale);
	if(!burst || m_impactTime <= 0.f) { return; }

	//弾が消えた後も、指定した時間で火花を片付ける。
	FTimerHandle timer;
	auto clear = FTimerDelegate::CreateUObject(burst, &UActorComponent::DestroyComponent, false);
	GetWorldTimerManager().SetTimer(timer, clear, m_impactTime, false);
}

//終了時にタイマーや登録を解除する。
void AEnemyBomb::EndPlay(const EEndPlayReason::Type _reason)
{
	GetWorldTimerManager().ClearTimer(m_timer);
	Super::EndPlay(_reason);
}
