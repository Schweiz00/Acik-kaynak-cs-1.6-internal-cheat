#pragma once

// =========================================================================
//  Paylaşılan cheat ayarları — menüden set edilir, hook'larda okunur.
// =========================================================================
namespace cheats {

struct Settings {
    // ESP
    bool  esp               = true;
    bool  esp_vis_glow      = true;   // 2D görünürlük glow (kutu): görünen=yeşil, duvar arkası=kırmızı
    bool  esp_chams         = true;   // duvar arkasındaki oyuncu modelini parlat
    // Hangi motor efekti kullanılsın — build almadan oyun içinde denenebilir:
    //   0 = GlowShell (renderfx=kRenderFxGlowShell, model etrafı parlar)
    //   1 = TransColor (rendermode=1, yarı saydam)
    //   2 = TransAdd  (rendermode=5, parlak toplamalı)
    //   3 = Glow      (rendermode=3, yarı saydam)
    int   esp_chams_mode    = 2;
    int   esp_chams_amt     = 255;    // yoğunluk (saydamlık / kabuk boyutu)
    // TEST: takım filtresini atla, yerel oyuncu hariç HERKESİ boya.
    // Efektin çalışıp çalışmadığını düşman tespitinden ayırmak için.
    bool  esp_chams_all     = true;

    // Takım renkleri (ESP kutusu / isim / snapline) — menüden değiştirilir.
    float col_t[4]  = { 1.00f, 0.27f, 0.27f, 1.0f };   // T  — kırmızı
    float col_ct[4] = { 0.27f, 0.59f, 1.00f, 1.0f };   // CT — mavi

    // ---------------------------------------------------------------
    //  3. SAHIS KAMERASI
    //  Motorun kendi chase-cam'i: cldll slot 15 (CL_IsThirdPerson) 1
    //  dondurulur, slot 16 (CL_CameraOffset) mesafeyi yazar.
    // ---------------------------------------------------------------
    bool  thirdperson       = false;
    float thirdperson_dist  = 110.f;  // kamera geri mesafesi (unit)

    // ---------------------------------------------------------------
    //  AYAK SESI HALKALARI
    //  Oyuncu kosarken ayagina genisleyen halka cizilir. Ses hook'u
    //  GEREKMEZ: hiz, origin farkindan turetilir — duvar arkasindaki
    //  oyuncular da ag uzerinden geldigi icin gorunur.
    // ---------------------------------------------------------------
    bool  footsteps         = false;
    float footstep_minspeed = 140.f;  // bu hizin ustu "duyulur kosu"
    float footstep_life     = 1.1f;   // halka omru (saniye)
    float footstep_radius   = 46.f;   // son yaricap (unit)
    bool  footstep_team     = false;  // takim arkadaslarini da goster

    // ---------------------------------------------------------------
    //  EL BOMBASI YORUNGE TAHMINI
    //  Kendi atisimiz: HL/CS atis formulu + PM_TraceLine ile ilk carpma.
    //  Havadaki bombalar: entity velocity'sinden ileri simulasyon.
    // ---------------------------------------------------------------
    bool  nade_predict      = false;  // havadaki bombalarin inis noktasi
    bool  nade_preview      = false;  // elimdeki bombayi atsam nereye duser
    int   nade_bounces      = 3;      // kac sekme simule edilsin
    bool  nade_landing_ring = true;   // inis noktasina halka ciz

    // ---------------------------------------------------------------
    //  REMOVALS  (HUD_AddEntity slot 20 uzerinden model kaldirma)
    // ---------------------------------------------------------------
    bool  no_smoke          = false;  // duman bombasi modeli ve duman bulutu
    bool  hide_ban_msg      = false;  // sunucudan gelen ban/kick yazilari
    bool  no_flash_model    = false;  // flashbang modeli ve beyaz ekran

    // Aimbot
    bool  aimbot            = false;
    bool  aimbot_silent     = true;   // true = cmd.viewangles'ı değiştir, görsel sabit
    float aimbot_fov        = 30.f;   // derece — crosshair'e bu koni içindeki en yakın düşman
    float aimbot_smooth     = 0.f;    // 0 = anlık snap, 1-20 = yumuşak takip
    int   aimbot_hitbox     = 0;      // 0=Head 1=Chest 2=Pelvis 3=Feet (varsayilan: kafa)
    bool  aim_auto_fire     = false;  // aimbot hedef bulunca ateş
    bool  aim_fov_circle    = true;   // ekranda FOV dairesini çiz
    bool  aim_wallcheck     = true;   // görünmeyen (duvar arkası) hedefi atla

    // -------------------------------------------------------------------
    //  SUNUCUYA GÖRÜNEN AÇI HUMANİZASYONU
    //
    //  ReAimDetector / HLGuard tarzı pluginler usercmd->viewangles'ı
    //  inceler. Tek tick'te 90-180 derece dönüp sonraki tick geri dönen
    //  "snap + snap-back" en kolay yakalanan imzadır.
    //
    //  Bu ayarlar sunucuya giden açının her tick en fazla kaç derece
    //  değişebileceğini ve ateşin ne zaman basılacağını belirler.
    //  aim_max_step = 8  ->  100 fps'te ~800 derece/sn (insan flick üst
    //  sınırı). Asla ışınlanma yok; hedefe yaklaşınca yavaşlar.
    // -------------------------------------------------------------------
    float aim_max_step      = 6.0f;   // derece / usercmd (1..15 arası)
    float aim_fire_tol      = 0.40f;  // hedefe bu kadar yaklaşınca ateş (derece)
    float aim_jitter        = 0.08f;  // derece, insan titremesi
    // SERT TOPLAM SINIR — ReAimDetector SENS varsayılanı 8°.
    // aim_max_step tek başına 6° olsa da aynı tick'e jitter ve punch
    // telafisi binince 8° aşılabilir. Bu değer komutun GERÇEK toplam
    // delta vektörünü kırpar; 8'in altında tutulmalı (7 güvenli).
    float aim_hard_cap      = 7.0f;   // derece / usercmd (3..8 arası)
    // Geri tepme telafisi oranı. 1.0 = tam (mermi hedefte), 0.98 = %2
    // recoil kalır. Tam telafi "no-recoil" gibi görünebilir; küçük bir
    // eksiklik insan görünümü verir ama isabeti neredeyse hiç bozmaz.
    float aim_punch_comp    = 0.98f;  // 0.50..1.00
    // Takip sırasında 1 tick hiç ilerlememe ihtimali (%). İnsan gözü
    // her tick pürüzsüz takip etmez; sakkad/düzeltme hareketleri olur.
    float aim_micro_pause   = 3.0f;   // % (0..10)

    // -------------------------------------------------------------------
    //  RAGEBOT  —  aimbot'un agresif profili.
    //
    //  Yukarıdaki aimbot "legit" profildir: dar FOV, tek sabit hitbox,
    //  isteğe bağlı yumuşatma, sticky hedef. Rage bunun karşıtı:
    //
    //    * 360° arama        — FOV 180'de koni kontrolü tamamen kapanır
    //    * yumuşatma YOK     — her zaman anlık snap
    //    * HITBOX TARAMASI   — head→chest→pelvis→feet sırayla denenir,
    //      GÖRÜNÜR olan ilk nokta hedef alınır. Tek hitbox + duvar
    //      kontrolü, kafası kapalı ama göğsü açık düşmanı tamamen
    //      reddediyordu; tarama bunu kurtarır.
    //    * sticky hedef YOK  — her tick en iyi adaya geçer
    //    * otomatik ateş + auto-stop
    //
    //  Rage açıkken aimbot toggle'ının ayrıca açık olması GEREKMEZ;
    //  profil legit ayarları ezer (bkz. cl_createmove.cpp AimParams).
    // -------------------------------------------------------------------
    bool  rage              = false;
    bool  rage_silent       = true;   // cmd.viewangles'ı değiştir, görsel sabit
    float rage_fov          = 180.f;  // 180 = tam arama (koni kontrolü kapalı)
    bool  rage_wallcheck    = true;   // kapalı aim noktasını atla
    bool  rage_hitbox_scan  = true;   // multipoint: head→chest→pelvis→feet
    int   rage_hitbox       = 0;      // tarama kapalıyken: 0=Head 1=Chest 2=Pelvis 3=Feet
    int   rage_priority     = 0;      // 0 = crosshair açısı, 1 = en yakın mesafe
    bool  rage_auto_fire    = true;   // hedef bulunca tetiğe bas
    bool  rage_auto_stop    = true;   // ateş tick'inde hareket girdisini kes

    // GERÇEK HITBOX HEDEFİ (kemik matrisi).
    //   Açık : aim noktası = modelin studio hitbox'ı × canlı bone matrisi.
    //          Animasyondan bağımsız DEĞİL — eğilen/zıplayan/yatan oyuncuda
    //          kafa gerçekten nerede ise orayı hedefler.
    //   Kapalı veya veri bayat: origin + sabit Z tahminine düşer.
    //   Düşman o kare ÇİZİLMEDİYSE (PVS/frustum dışı) kemik verisi
    //   yoktur — bu durumda otomatik olarak tahmin kullanılır.
    bool  rage_bone_aim     = true;

    // Diğer
    // -------------------------------------------------------------------
    //  LEGITBOT  -  ZeMon LegitBot mantiginin bu mimariye uyarlanmis hali.
    //  Acikken mevcut aimbot/rage YERINE ayri kod yolu calisir
    //  (bkz. features/legitbot.cpp).
    // -------------------------------------------------------------------
    bool  legitbot          = false;
    int   lgt_priority      = 0;       // 0 = crosshair (FOV acisi), 1 = mesafe
    float lgt_fov           = 8.f;     // derece (1..180)
    bool  lgt_team_filter   = true;    // true = sadece dusmanlar, false = herkes
    bool  lgt_visible       = true;    // duvar arkasindaki hedefi atla
    bool  lgt_psilent       = false;   // sadece cmd viewangles degisir (false = gorunur kilit)
    float lgt_smooth        = 6.f;     // 1..30 - QPC tabanli yumusatma
    float lgt_smooth_fire   = 6.f;     // ates / autoshoot sirasindaki smoothing
    int   lgt_react         = 60;      // ms hedef degisiminde tepki suresi
    bool  lgt_pred          = false;   // hedef hizina gore ileri tahmin
    int   lgt_pred_ms       = 50;      // tahmin ufku (ms)
    bool  lgt_multipoint    = false;   // hitbox icinde 6 ek nokta dene
    float lgt_mp_scale      = 75.f;    // 50..100 - nokta olcegi
    bool  lgt_hit_head      = true;
    bool  lgt_hit_chest     = false;
    bool  lgt_hit_stomach   = false;
    bool  lgt_hit_legs      = false;

    // AC Bypass / ReAimDetector bypass
    bool  lgt_reaim_bypass  = true;    // uzak hedefte adim limiti
    float lgt_ac_strength   = 100.f;   // %0..%200 - limitlerin olcegi

    // Ates
    bool  lgt_autoshoot     = false;
    int   lgt_shoot_delay   = 80;      // ms - kilitlenmeden sonra ilk atis
    int   lgt_shot_interval = 120;     // ms - iki atis arasi (min 20)
    bool  lgt_tapping       = false;   // spray yerine tek tek atis
    bool  lgt_autoscope     = false;   // sniper'da otomatik zoom

    // Geri tepme kontrolu
    bool  lgt_recoil        = false;
    int   lgt_recoil_start  = 3;       // art arda punch artisi esigi
    float lgt_recoil_smooth = 4.f;     // 1..30
    float lgt_recoil_fov    = 0.f;     // >0 ise recoil sirasinda arama FOV'u
    float lgt_recoil_pitch  = 100.f;   // %0..200
    float lgt_recoil_yaw    = 100.f;   // %0..200

    // Gorsel
    bool  lgt_fov_circle    = true;

    bool  bhop              = false;
    bool  bhop_strafe       = true;   // bunny sırasında SYNC'i yüksek tutar
    bool  triggerbot        = false;  // sadece crosshair hedefte iken ateş
    bool  no_recoil         = false;

    // -------------------------------------------------------------------
    //  SEED-SENKRON NO-SPREAD  (UZAK SUNUCUDA DA ÇALIŞIR)
    //
    //  Weapon spread seed'den üretilir ve seed = komut SIRA NUMARASI
    //  (CL_PredictMove'da kanıtlandı). Seed'i seçemeyiz, ama:
    //    * sonuç yalnızca (seed & 0xFF)'e bağlı  → toplam 256 olasılık
    //    * sayaç 1'er arttığı için bu 256 değer SIRAYLA gelir
    //  Yani bekleme olasılıksal değil, DETERMİNİSTİK. Saçılması eşiğin
    //  altında olan seed gelene kadar ateşi tutarız.
    //
    //  256 baytın tamamı hesaplandı (shared_random.h ile birebir):
    //    en dar  : bayt 9   → max(|x|,|y|) = 0.0306   ← sıfır sapma YOK
    //    en geniş: bayt 201 → 0.938
    //    ortalama: 0.504                              ← filtre kapalıyken
    //  Eşik 0.03'ün altında hiçbir seed geçmez.
    //
    //  EŞİK / MAX_HOLD DENGESİ — "temiz atış" = eşiğin altında çıkan atış.
    //  max_hold dolunca saçılma kötü olsa bile ateş edilir, yani asıl
    //  garantiyi max_hold verir:
    //
    //    eşik | mh=6  mh=10  mh=20 | %100 için gereken mh
    //    -----+---------------------+----------------------
    //    0.20 |  45%   57%    79%  |  53
    //    0.25 |  64%   79%    94%  |  35
    //    0.30 |  73%   90%   100%  |  19   ← seçilen
    //    0.40 |  88%   97%   100%  |  15
    //
    //  VARSAYILAN: 0.30 + max_hold 8 + %30 insan payı
    //    Tek başına max_hold 8 → temiz atış ~%80. Üstüne kötü seed'lerin
    //    %30'u bilerek ateşlenince temiz oran ~%70'e iner; ayrıca kod
    //    üst üste 8 temiz atıştan sonra zorla GENİŞ bir seed bekler.
    //    Yani hiçbir zaman uzun bir "perfect" seri oluşmaz.
    //
    //    EK KATMANLAR (insan payı artık sabit değil):
    //      * Temiz seri uzadıkça kötü seed kabul oranı +%4/atış artar
    //        (taban %30 → tavan %85). 5-6 temiz atıştan sonra seri
    //        neredeyse kesin bozulur.
    //      * İyi seed gelse bile %2.5 ihtimalle o komut ateşlenmez
    //        (tetik disiplini) → tam düzenli atış aralığı oluşmaz.
    //      * max_hold her beklemede ±1 rastgeleleşir → "hep 8 komut"
    //        deseni yok.
    //
    //    Neden %100'den vazgeçtik: ReAimDetector tarzı pluginler "clean
    //    shot" oranını sayar. %100 temiz atış, insan oyuncuda istatistiksel
    //    olarak imkânsızdır ve doğrudan nospread damgası yer.
    //
    //  Eşiği düşürmek sapmayı daraltır ama beklemeyi büyütür. max_hold'u
    //  büyütmek temiz oranı artırır (daha çok yakalanma riski), küçültmek
    //  düşürür (daha çok ıska). 8 + %30 dengeli başlangıç.
    //
    //  NOT: bu eşik saçılma ÇARPANIDIR, açı değil. Gerçek sapma =
    //  çarpan x silahın o anki isabet katsayısı. Koşarken/zıplarken o
    //  katsayı büyüdüğü için durmak hâlâ eşikten daha belirleyicidir.
    // -------------------------------------------------------------------
    bool  nospread_seed     = false;
    float nospread_thresh   = 0.30f;  // kabul edilen max |x|,|y|
    int   nospread_max_hold = 8;      // üst üste en fazla kaç komut tutulsun
                                      //   0 = SINIRSIZ (asla zorla ateş etme)
    int   nospread_skip     = 30;     // kötü seed'lerin %kaçı BİLEREK ateşlenir.
                                      //   Temiz seri uzadıkça +%4/atış artar
                                      //   (tavan %85). %100 temiz atış dizisi
                                      //   sunucu tarafında en net nospread
                                      //   kanıtıdır; bu "insan payı" seriyi bozar.
                                      //   0 = hiç kötü atış (önerilmez).
    int   nospread_seq_off  = 1;      // sequence + bu = gönderilecek komutun seed'i

    // Yerel mp.dll yaması — SADECE kendi listen-server'ında (host) çalışır.
    // Uzak sunucuya bağlıyken istemcide mp.dll yüklü olmadığı için HİÇBİR
    // etkisi yoktur; uzak sunucuda spread'i kaldırmak istemci tarafından
    // mümkün değildir. Bu yüzden varsayılan KAPALI.
    bool  no_spread         = false;
};

extern Settings g;

} // namespace cheats
