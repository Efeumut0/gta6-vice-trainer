#pragma once
// Every word the emote wheel shows. The wheel is drawn by PlayerVitals.dll, which has no translations of its own:
// the trainer sends these in the chosen language (emoteText).
namespace emote_text {
enum Id { PageTitle, PickOne, GroupTag, PropTag, WalkTag, NewTag, LoopTag, OnceTag, NewBadge, TryBadge, WalkBadge,
          PlayersBadge, KeysLine, PartyLine, PartyOnLine, CannotNow, Waiting, Nobody, PartyOff, StoppedAll, PlayFirst, Count };
// %d: how many people, in the texts that have one.
inline constexpr const char* source[] = {
    "DANSLAR",
    "DANS SEÇ",
    "%d KİŞİLİK GRUP DANSI",
    "SANDALYELİ, DENEME",
    "W İLE YÜRÜRKEN DE SÜRER",
    "YENİ DANS",
    "SEN DURDURANA KADAR SÜRER",
    "BİR KEZ OYNAR",
    "YENİ",
    "DENEME",
    "YÜRÜ",
    "%d KİŞİ",
    "SEÇ: FARE, 1-8, SAĞ ANALOG   -   SAYFA: TEKERLEK, LT/RT   -   VAZGEÇ: 0, B",
    "Y: YAKINDAKİLER DE DANS ETSİN   -   R, X: HEPSİNİ DURDUR",
    "Y: YAKINDAKİLER BIRAKSIN   -   R, X: HEPSİNİ DURDUR",
    "Şu anda dans edemezsin",
    "3 metre içinde birini bekliyor",
    "3 metre içinde kimse yok",
    "Grup dansında yakındakiler katılmaz",
    "Dans ve müzik durdu",
    "Önce bir dans aç",
};
static_assert(sizeof(source) / sizeof(source[0]) == Count);
}
