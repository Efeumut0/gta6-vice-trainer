#pragma once
#include <cstddef>
namespace extras {
// Parked vehicle selection checks live slots and round-trips entity references.
inline constexpr bool vehicle_access_enabled = true;
enum Page { Home, Movement, Vehicle, Player, World, Settings, PageCount };
inline constexpr int partial_vitals = -17;
inline constexpr int queue_full = -18, duplicate_request = -19, jump_speed_limit = -20;
inline constexpr int freecam_off = -21, level_limit = -22, relationship_locked = -23, cancelled = -24;
inline constexpr int discover_place_count = 1410; // vice-reference/src/discover_places.inc
inline constexpr int set_speed = 7; // extraControl: id 0 noclip, 1 free cam; option metres per second
inline constexpr int take_wheel = 8; // extraControl: mouse wheel notches since the last call, up positive
inline constexpr int in_world = 9; // extraControl: 1 while the player has been in the world for a few seconds
inline constexpr int menu_open = 10; // extraControl: called every frame the menu is open, so its keys do not open the emote wheel
inline constexpr int tagged_results = 5, submit_action = 6, toggle_at_execution = 63;
inline constexpr int option_slots = 64; // a queued command is id * option_slots + option
inline constexpr int not_supported = -25, already_done = -26, story_only = -27, search_running = -28;
inline constexpr int no_strike_target = -29, strike_too_close = -30, drive_first = -31;
inline constexpr int emote_files_missing = -32, emote_other_mod = -33, emote_files_bad = -34;
enum Id { Jump, Run, Launch, Step, Partner, Bring, Repair, Wash, Tyres, Flip, Boost, Stop, CarJump, Doors, Engine, Headlights, AutoRepair, Nearest, Kit, Stars, AllVitals, Clock, ShiftClock, FreezeClock, Slow, Weather, Gravity, Traffic, Peds, Scatter, Radio, Camera, Effects, RemoveTracker, DisableAlarm, Refuel, Nitro, ExplosiveAmmo, OneShotKill, Noclip, SelectVehicleTarget, ClearVehicleTarget, Freecam, FreecamTeleport, NoRagdoll, Relationship, CriminalRecord, RevealMap, DiscoverPlaces, RapidFire, FreecamPause,
    // New in this release, all marked experimental until they prove themselves.
    PoliceIgnore, ClearWanted, ClearHeat, NoRecoil, Airstrike, Invisible, Breath, SuperPowers, Training, BodyShape,
    CharacterFix, SwitchLead, IndoorRun, HeroFlight, WaterWalk, VehicleArmour, EnginePower, TopSpeed, Cruise,
    CleanSpawned, VehiclePreview, Rain, Snow, Wind, Lightning, ClearArea, Bodyguard, DamageTaken,
    EmoteWheel, EmoteStop, EmoteParty, EmoteMusic, Count };
struct Feature { Page page; const char* label; const char* description; const char* choices[36]; int count; bool toggle; bool experimental = false; };
inline constexpr Feature features[] = {
    {Movement, "Süper zıplama", "Yaya durumdayken her zıplamaya bir kez güç katar.", {"Kapalı", "Açık"}, 2, true},
    {Movement, "Hızlı koşu", "Koşma hızını ayarlar.", {"Normal", "1.5x", "2x", "3x"}, 4, false},
    {Movement, "Yukarı ışınlan", "Yaya durumdayken seni 25 metre yukarı taşır.", {}, 0, false},
    {Movement, "İleriye git", "Baktığın yönde 5 metre ilerletir.", {}, 0, false},
    {Movement, "Diğer karaktere git", "Ulaşılabiliyorsa diğer ana karakterin yanına gider.", {}, 0, false},
    {Movement, "Diğer karakteri getir", "Diğer ana karakteri yanına getirir.", {}, 0, false},
    {Vehicle, "Aracı onar", "Bindiğin aracın hasarını onarır.", {}, 0, false},
    {Vehicle, "Aracı yıka", "Aracın gövdesindeki kiri temizler.", {}, 0, false},
    {Vehicle, "Lastikleri onar", "Hasarlı lastikleri onarır.", {}, 0, false},
    {Vehicle, "Aracı düzelt", "Devrilen aracı yönünü koruyarak tekerlerinin üstüne getirir.", {}, 0, false},
    {Vehicle, "Aracı hızlandır", "Aracın ileri hızını saniyede 15 metre artırır.", {}, 0, false},
    {Vehicle, "Aracı durdur", "Aracın hızını sıfırlar.", {}, 0, false},
    {Vehicle, "Aracı zıplat", "Aracı yukarı doğru iter.", {}, 0, false},
    {Vehicle, "Araç kapıları", vehicle_access_enabled ? "Kapıları kontrol eder. Yaya durumdayken Kilidi aç, yakındaki aracı seçer." : "Bindiğin aracın kapılarını kontrol eder.", {"Aç", "Kapat", "Kilitle", "Kilidi aç"}, 4, false},
    {Vehicle, "Araç motoru", "Motoru çalıştırır veya durdurur.", {"Çalıştır", "Durdur"}, 2, false},
    {Vehicle, "Farlar", "Farları açar, kapatır veya normal ayara döndürür.", {"Normal", "Aç", "Kapat"}, 3, false},
    {Vehicle, "Otomatik onarım", "Hedef aracı veya bindiğin aracı düzenli aralıklarla onarır.", {"Kapalı", "Açık"}, 2, true},
    {Vehicle, "Yakındaki araca bin", vehicle_access_enabled ? "Seçili veya yakındaki uygun aracın kilidini açıp sürücü koltuğuna bindirir." : "Oyun 50 metre içinde uygun araç bulursa bindirir.", {}, 0, false},
    {Player, "Silah seti ver", "Hikâye modundaki dört silah setinden birini verir.", {"Temel", "Silahşor", "Ağır silahlar", "Gizlilik"}, 4, false},
    {Player, "Aranma seviyesini ayarla", "Kovalamacayı bitirip seçtiğin yıldız sayısını uygular.", {"0", "1", "2", "3", "4", "5", "6"}, 7, false},
    {Player, "Tüm karakter değerlerini doldur", "Altı karakter değerinden üst sınırı bilinenleri doldurur.", {}, 0, false},
    {World, "Günün vakti", "Oyun saatini seçtiğin vakte getirir.", {"Şafak", "Öğle", "Gün batımı", "Gece yarısı"}, 4, false},
    {World, "Saati ileri veya geri al", "Oyun saatini bir saat ileri veya geri alır.", {"+1 saat", "-1 saat"}, 2, false},
    {World, "Saati dondur", "Oyun saatini durdurur veya yeniden başlatır.", {"Kapalı", "Açık"}, 2, true},
    {World, "Oyun hızı", "Oyunun akış hızını ayarlar.", {"Normal", "75%", "50%", "25%"}, 4, false},
    {World, "Hava durumu", "Oyundaki hava türlerinden birini seç ve sabit tut. Normal ile denetimi oyuna bırak.", {"Normal", "Yüksek basınç", "Yüksek basınç, serin", "Açık hava", "Açık, serin", "Güneşli", "Dağınık bulutlu", "Bulutlu", "Değişken", "Yoğun bulutlu", "Hafif kapalı", "Aydınlık kapalı", "Kapalı", "Puslu", "Puslu, serin", "Yoğun pus", "Hafif sisli", "Parçalı sis", "Sisli", "Yoğun sis", "Deniz sisi", "Çise", "Sağanak", "Kuvvetli sağanak", "Kuvvetli sağanak 2", "Yağmurlu", "Şiddetli yağmur", "Fırtına yaklaşıyor", "Gök gürültülü", "Şimşekli", "Gök gürültülü fırtına", "Tropik fırtına", "Kasırga", "Kum fırtınası"}, 34, false, true},
    {World, "Yer çekimi", "Dünyadaki yer çekimini ayarlar.", {"Normal", "Düşük", "Çok düşük", "Yok"}, 4, false},
    {World, "Trafik yoğunluğu", "Trafikteki araç yoğunluğunu ayarlar.", {"Normal", "Yok", "25%", "50%", "150%", "200%"}, 6, false, true},
    {World, "Yaya yoğunluğu", "Çevredeki yaya yoğunluğunu ayarlar.", {"Normal", "Yok", "25%", "50%", "150%", "200%"}, 6, false, true},
    {World, "Yayaları kaçır", "Çevredeki yayaların kaçmasını sağlar.", {"Kapalı", "Açık"}, 2, true},
    {World, "Sonraki radyo parçası", "Radyoda sonraki parçaya geçer.", {}, 0, false},
    {World, "Kamera sarsıntısını durdur", "Oyun kamerasındaki mevcut sarsıntıyı keser.", {}, 0, false},
    {World, "Görüntü filtresini temizle", "Etkin renk ve ışık filtresini kaldırır.", {}, 0, false},
    {Vehicle, "Takip cihazını kaldır", "Hedefteki veya bindiğin araçtaki doğrulanmış takip cihazını çıkarır.", {}, 0, false},
    {Vehicle, "Alarmı kapat", "Hedefteki veya bindiğin araçtaki etkin alarmı kapatır.", {}, 0, false},
    {Vehicle, "Yakıtı doldur", "Bindiğin veya seçtiğin aracın yakıtını doldurur.", {}, 0, false},
    {Vehicle, "Sınırsız nitro", "Araca nitro takar ve sürerken dolu tutar.", {"Kapalı", "Açık"}, 2, true},
    {Home, "Patlayıcı mermiler", "Nişan alınan hedefe veya vurulan noktaya ateş edildiğinde patlama oluşturur.", {"Kapalı", "Açık"}, 2, true},
    {Home, "Tek atışta öldürme", "Nişan alınan karakterleri tek atışta öldürür.", {"Kapalı", "Açık"}, 2, true},
    {Player, "No clip", "Çarpışmayı kapatır ve kameranın baktığı yöne WASD, Boşluk, Ctrl ve Shift ile uçmanı sağlar. Hızı Ayarlar'dan değişir.", {"Kapalı", "Açık"}, 2, true},
    {Vehicle, "Baktığım aracı seç", "Kameranın ortasında ilk görülen aracı seçer.", {}, 0, false},
    {Vehicle, "Araç hedefini bırak", "Araç işlemlerini normal araç seçimine döndürür.", {}, 0, false},
    {Movement, "Free cam", "Kamerayı karakterden ayırır. WASD, Boşluk ve Ctrl ile gezer, fare veya kolla bakarsın. Shift hızlandırır.", {"Kapalı", "Açık"}, 2, true},
    {Movement, "Free cam konumuna ışınlan", "Free cam açıkken karakteri kameranın bulunduğu noktaya taşır.", {}, 0, false},
    {Player, "Ragdoll engeli", "Karakter çarpma, düşme ve patlamalarda yere yığılmaz; araçtan ve motordan düşmez, camdan fırlamaz.", {"Kapalı", "Açık"}, 2, true},
    {Player, "İlişki puanı", "Lucia ile Jason arasındaki ilişki puanını artırır ya da kötü bir olay yaşanmış gibi düşürür.", {"0", "-25", "-10", "+10", "+25", "100"}, 6, false},
    {Player, "Suç sicili seviyesi", "Oynadığın karakterin suç sicilini bir kademe artırır veya azaltır (0-3).", {"Artır", "Azalt"}, 2, false},
    {World, "Harita sisini kaldır", "Duraklatma haritasındaki sisin tamamını kaldırır; dükkanları ve yerleri keşfetmez. Kayda yazılır ve geri alınamaz; onay için iki kez bas.", {}, 0, false},
    {World, "Yerleri keşfet", "Haritadaki dükkanları ve yerleri keşfetmek için karakteri sırayla hepsinin yanına ışınlar, bitince başladığın yere döndürür. Duraklatma menüsünde bekler; çalışırken iki kez basınca iptal olur.", {}, 0, false},
    {Home, "Hızlı atış", "Ateş tuşunu basılı tuttukça silahın seri ateş eder: tabanca ve keskin nişancı tüfeği de taramalı gibi sıkar. Yaya ve araçta, fareyle ve kolla çalışır.", {"Kapalı", "Açık"}, 2, true},
    {Movement, "Free cam zamanı durdur", "Kamerayla gezerken dünyayı durdurur. Free cam kapanınca oyun hızını geri yükler.", {"Kapalı", "Açık"}, 2, true},
    {Home, "Polis beni yok saysın", "Polis seni görse de peşine düşmez. Kapatınca eski haline döner.", {"Kapalı", "Açık"}, 2, true, true},
    {Home, "Aranmayı sil", "Yıldızları ve kovalamacayı bitirir, polisin arama bölgesini de temizler.", {}, 0, false, true},
    {Home, "Eşkâli temizle", "Polisin elindeki kıyafet, görünüş ve araç bilgisini siler; arama bölgesi kapanır.", {}, 0, false, true},
    {Home, "Geri tepme ve saçılma yok", "Elindeki silah ateş ederken sekmez, mermiler nişan aldığın yere gider.", {"Kapalı", "Açık"}, 2, true, true},
    {Player, "Hava saldırısı", "Kameranın baktığı noktaya art arda patlamalar indirir. Yakınına çağırırsan sen de zarar görürsün.", {}, 0, false, true},
    {Player, "Görünmezlik", "Karakterin görünmez olur. Sesini ve ateşini yine fark edebilirler.", {"Kapalı", "Açık"}, 2, true, true},
    {Player, "Sınırsız nefes", "Su altında nefesin bitmez.", {"Kapalı", "Açık"}, 2, true, true},
    {Player, "Süper güçler", "Yumrukların insanları ve araçları savurur. Yüksekten inersen yere çakılır, çevrene şok dalgası yayarsın.", {"Kapalı", "Açık"}, 2, true, true},
    {Player, "Antrenman seviyesi", "Oynadığın karakterin güç, kondisyon ve odak seviyesini değiştirir. Kayda yazılır.", {"Hepsi en yüksek", "Güç en yüksek", "Kondisyon en yüksek", "Odak en yüksek", "Hepsi en düşük"}, 5, false, true},
    {Player, "Vücut şekli", "Jason veya Lucia'nın vücudunu değiştirir. Kayda yazılmaz; Normal ile kendi vücuduna döner.", {"Normal", "Zayıf", "Fit", "Kaslı", "Çok kaslı", "Kilolu", "Çok kilolu"}, 7, false, true},
    {Player, "Karakter fix", "Görünmez kalan, donan veya başka modelde takılan karakteri düzeltir ve seni kendi karakterine döndürür.", {}, 0, false, true},
    {Movement, "Jason / Lucia değiştir", "Diğer ana karaktere bulunduğun yerde geçer. Yaya olmalısın, görev içinde kullanma.", {}, 0, false, true},
    {Movement, "İç mekânda koş", "Dükkân ve ev gibi yalnızca yürünen yerlerde de koşabilirsin.", {"Kapalı", "Açık"}, 2, true, true},
    {Movement, "Süper kahraman uçuşu", "Havada süzülür ve baktığın yöne uçarsın. W ilerler, Shift hızlanır, Boşluk yükselir, Ctrl alçalır; yere değince iner ve kapanır. Kolda sol çubuk, RT ve LT.", {"Kapalı", "Açık"}, 2, true, true},
    {Movement, "Suda yürü", "Suya batmadan yüzeyinde yürür ve koşarsın.", {"Kapalı", "Açık"}, 2, true, true},
    {Vehicle, "Araç zırhı", "Bindiğin araç hasar almaz, ezilmez ve lastikleri patlamaz.", {"Kapalı", "Açık"}, 2, true, true},
    {Vehicle, "Motor gücü", "Bindiğin aracın motor gücünü artırır.", {"Normal", "1.5x", "2x", "3x", "5x", "10x"}, 6, false, true},
    {Vehicle, "Azami hız", "Bindiğin aracın hız sınırını yükseltir.", {"Normal", "+25%", "+50%", "+100%", "+200%"}, 5, false, true},
    {Vehicle, "Hız sabitleyici", "Açtığın andaki hızı korur. Fren veya el freni kapatır.", {"Kapalı", "Açık"}, 2, true, true},
    {Vehicle, "Eski çağrılanları sil", "Yeni araç çağırınca önceki çağrılanları siler. Bindiğin, içinde biri olan veya üzerine kaydettiğin araca dokunmaz.", {"Kapalı", "Açık"}, 2, true, true},
    {Vehicle, "Araç önizlemesi", "Araç çağır satırındayken seçili aracı önünde saydam gösterir.", {"Kapalı", "Açık"}, 2, true, true},
    {World, "Yağmur", "Yağmurun şiddetini havadan bağımsız ayarlar. Bazı PC sürümleri yağmur damlalarını çizmez.", {"Havaya göre", "Yok", "Çise", "Hafif", "Normal", "Şiddetli"}, 6, false, true},
    {World, "Kar", "Kar yağdırır; araçlar ve çimenler beyazlar. Yağarken hava türünü kendisi seçer. Bazı PC sürümleri kar tanelerini çizmez.", {"Kapalı", "Hafif", "Orta", "Yoğun", "Tipi"}, 5, false, true},
    {World, "Rüzgâr", "Rüzgârın hızını ayarlar.", {"Normal", "Yok", "Hafif", "Orta", "Kuvvetli", "Fırtına"}, 6, false, true},
    {World, "Şimşek çaktır", "Gökyüzünde bir şimşek çaktırır.", {}, 0, false, true},
    {World, "Çevreyi temizle", "Çevrendeki insanları ve araçları siler. Sana, yolcularına, aracına ve görev karakterlerine dokunmaz.", {"30 metre", "60 metre", "120 metre"}, 3, false, true},
    {Player, "Koruma çağır", "Yanına seni savunan bir koruma getirir; en fazla dört tane. Gönder hepsini yollar.", {"Çağır", "Gönder"}, 2, false, true},
    {Player, "Alınan hasar", "Kurşun, yumruk, çarpma, patlama, yangın ve düşmeden aldığın hasarı azaltır veya artırır. Seni tek seferde öldüren darbeyi geri çevirmez.", {"Normal", "10%", "25%", "50%", "75%", "150%", "200%", "300%", "500%"}, 9, false, true},
    {Movement, "Dans çarkı", "B tuşunu veya kolda sol yön tuşunu basılı tut, dansı seç ve bırak. Durmak için yürü. İlk açışta dans dosyaları onayınla iner (566 MB).", {"Kapalı", "Açık"}, 2, true, true},
    {Movement, "Dansı bırak", "Senin ve katılan herkesin dansını ve müziği durdurur.", {}, 0, false, true},
    {Movement, "Yakındakiler de dans etsin", "Bir dans başlattığında çevrendeki insanlar da katılır. Kalabalıkta oyunu yavaşlatabilir.", {"Kapalı", "25 metre", "50 metre", "100 metre"}, 4, false, true},
    {Movement, "Dans müziği", "Dansların müziğinin sesini ayarlar. Yayın yapıyorsan kapat: şarkılar telifli.", {"Normal", "Kısık", "Kapalı"}, 3, false, true},
};
static_assert(sizeof(features)/sizeof(features[0]) == Count);
}

