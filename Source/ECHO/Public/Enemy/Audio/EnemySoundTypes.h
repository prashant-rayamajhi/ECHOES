#pragma once
#include "CoreMinimal.h"
#include "EnemySoundTypes.generated.h"

//音を鳴らす場面。
UENUM(BlueprintType)
enum class EEnemySound : uint8
{
    Step,
    Swing,
    Hit,
    Armor,
    Clash,
    Break,
    Draw,
    Dodge,
    Land,
    Death,
    Rise,
    Spawn,
    Fade,
    Cast,
    Blast
};
