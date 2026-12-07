// Called only on the game script thread, with a valid local ped.
static bool restoreStamina(Ped ped) {
    const auto before=nativeFailureCount();
    float max=PED::_GET_PED_MAX_STAMINA(ped);
    float current=PED::_GET_PED_STAMINA(ped);
    if(nativeFailureCount()!=before || !std::isfinite(max) || max<=0.f ||
       !std::isfinite(current) || current<0.f)return false;
    if(current>=max*.99f)return true;
    PED::_RESTORE_PED_STAMINA(ped,max);
    float after=PED::_GET_PED_STAMINA(ped);
    return nativeFailureCount()==before && std::isfinite(after) && after>=max*.99f;
}
