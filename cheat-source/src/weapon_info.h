#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>

namespace weapon_info {
// Class, maker, calibre and firing mode from the game's item catalog, as Riptide lists them (MIT, licenses/Riptide.txt).
struct Entry { uint32_t type; const char* cls; const char* maker; const char* caliber; const char* fire; };
inline constexpr Entry catalog[] = {
    {0x01B42DD9u, "Compact Assault Rifle", "Kozlov", "7.62×39mm", "Full Auto"},
    {0x13A8DC79u, "Sporting Sniper Rifle", "Fortune & Son", "6.5mm", "Bolt Action"},
    {0x1CDD313Eu, "Bullpup Rifle", "Hillinger", "5.56×45mm", "3-Round Burst"},
    {0x1FEF3CBDu, "Rocket Launcher", "Hauners Industries", "66mm Rocket", "Single Shot"},
    {0x218CBD7Du, "Semi-Auto Stubby Shotgun", "Girardi", "12-Gauge", "Semi-Auto"},
    {0x241C85A2u, "Micro SMG", "Wortham", "9mm", "Full Auto"},
    {0x298D4E30u, "Carbine Rifle", "Duke", "5.56×45mm", "Full Auto"},
    {0x29EB8AE0u, ".50 Cal Pistol", "Fairview Firearms", ".50 Magnum", "Semi-Auto"},
    {0x2E40179Cu, "Semi-Auto Shotgun", "Girardi", "12-Gauge", "Semi-Auto"},
    {0x2F824957u, "Combat Sniper Rifle", "Fairview Firearms", ".338 Magnum", "Bolt Action"},
    {0x362C337Eu, "Military Pistol", "Girardi", "9mm", "Semi-Auto"},
    {0x3A7F4DE1u, "Double Barrel Shotgun", "Shrewsbury", "12-Gauge", "Break Action"},
    {0x3B209582u, "Tactical SMG", "Deever Tech", "9mm", "3-Round Burst"},
    {0x3DB03763u, "Hunting Sniper Rifle", "Shrewsbury", "7.62×51mm", "Bolt Action"},
    {0x40C2BFB8u, "Compact Revolver", "Wortham", ".38 Special", "Semi-Auto"},
    {0x42A2194Au, "Combat SMG", "Schlamm", "9mm", "Full Auto"},
    {0x5694B416u, "Small Game Rifle", "Wortham", ".22 LR", "Semi-Auto"},
    {0x5875B5DCu, "Service Pistol", "Klose", "9mm", "Semi-Auto"},
    {0x58A6DAA2u, "Automatic Pistol", "Klose", "9mm", "Full Auto"},
    {0x5DD5E66Du, "Assault Rifle", "Kozlov", "7.62×39mm", "Full Auto"},
    {0x5DDF8E20u, "Rocket Launcher", "Hauners Industries", "66mm Rocket", "Single Shot"},
    {0x5EA6E528u, "Heavy SMG", "Bohemia Zbraň Industries", "9mm", "Full Auto"},
    {0x62315124u, "Auto Shotgun", "Kozlov", "12-Gauge", "Full Auto"},
    {0x63701876u, "Heavy Pistol", "Duke", ".45 Cal", "Semi-Auto"},
    {0x63900E61u, "Magnum Revolver", "Duke", ".357 Magnum", "Semi-Auto"},
    {0x6EE185ACu, "Sporting Shotgun", "Mason & Keen", "12-Gauge", "Break Action"},
    {0x7115D13Au, "Rotary Grenade Launcher", "Deever Tech", "40mm Grenade", "Semi-Auto"},
    {0x73C0E6BDu, "Stubby Shotgun", "Fortune & Son", "12-Gauge", "Pump Action"},
    {0x77080F3Eu, "Combat Rifle", "Wortham", "5.56×45mm", "Semi-Auto"},
    {0x78F78BADu, "Assault SMG", "Armurerie de Belgique", "5.7×28mm", "Full Auto"},
    {0x796A1F2Au, "Special Revolver", "Hawk & Little", ".44 Magnum", "Semi-Auto"},
    {0x817F229Bu, "Machine Pistol", "Zhang Wu", "9mm", "Full Auto"},
    {0x8A47693Cu, "Combat Shotgun", "Goodwin", "12-Gauge", "Semi-Auto"},
    {0x9A605B86u, "Compact Grenade Launcher", "Hillinger", "40mm Grenade", "Single Shot"},
    {0x9B877501u, "Military SMG", "Vom Feuer", "9mm", "Full Auto"},
    {0x9C7767FEu, "", "Arras", "", "Single Shot"},
    {0x9FCAD864u, "Tactical Pistol", "Schlamm", "9mm", "Semi-Auto"},
    {0xA0F6D6A7u, "Compact Pistol", "Scorpio", ".380 Cal", "Semi-Auto"},
    {0xA4C51AAEu, "Heavy Shotgun", "Girardi", "12-Gauge", "Semi-Auto"},
    {0xA96D4140u, "Heavy Revolver", "Scorpio", ".44 Magnum", "Semi-Auto"},
    {0xACBF3E81u, "Marksman Rifle", "Hillinger", "7.62×51mm", "Semi-Auto"},
    {0xB0942FB7u, "Double Action Revolver", "Hawk & Little", ".38 Special", "Semi-Auto"},
    {0xB371B958u, "Special Carbine", "Vom Feuer", "5.56×45mm", "Full Auto"},
    {0xB46F4EFEu, "Burst Pistol", "Girardi", "9mm", "3-Round Burst"},
    {0xC4E9D4EDu, "Advanced Sniper Rifle", "Shrewsbury", "7.62×51mm", "Bolt Action"},
    {0xCECD88ABu, "", "Arras", "", "Single Shot"},
    {0xCF339C0Du, "Marksman Elite Rifle", "Hillinger", "7.62×51mm", "Semi-Auto"},
    {0xD1882243u, "Combat Machine Gun", "Armurerie de Belgique", "5.56×45mm", "Full Auto"},
    {0xD20C3144u, "Battle Rifle", "Armurerie de Belgique", "7.62×51mm", "Full Auto"},
    {0xDD26FA33u, "Sporting Sawed-Off", "Mason & Keen", "12-Gauge", "Break Action"},
    {0xE685E32Fu, "Tactical Rifle", "Hawk & Little", "9mm", "Semi-Auto"},
    {0xEDDA1BF8u, "Compact Military SMG", "Vom Feuer", "9mm", "Full Auto"},
    {0xF238661Cu, "Pump Action Shotgun", "Fortune & Son", "12-Gauge", "Pump Action"},
    {0xF2FB85F4u, "Assault Machine Gun", "Goodwin", "7.62×51mm", "Full Auto"},
    {0xF591E1D5u, "", "Coil", "", "Single Shot"},
    {0xF6A49C8Cu, "Double Barrel Sawed-Off", "Shrewsbury", "12-Gauge", "Break Action"},
    {0xF6F083A9u, "Heavy Sniper Rifle", "Fairview Firearms", ".50 BFG", "Semi-Auto"},
};
inline const Entry* find(uint32_t type) {
    const auto it = std::lower_bound(std::begin(catalog), std::end(catalog), type,
        [](const Entry& e, uint32_t t) { return e.type < t; });
    return it != std::end(catalog) && it->type == type ? it : nullptr;
}
}
