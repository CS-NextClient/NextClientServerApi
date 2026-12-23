#include "natives.h"

void AddNatives_All()
{
    AddNatives_NextClient();
    AddNatives_CvarSandbox();
    AddNatives_PrivatePrecache();
    AddNatives_ViewmodelFX();
    AddNatives_DeathNoticeWpnIcon();
    AddNatives_HudSprite();
    AddNatives_Miscellaneous();
    AddNatives_Radar();
    AddNatives_Hwid();
    AddNatives_WeaponSoundOverride();
    AddNatives_Material();
}
