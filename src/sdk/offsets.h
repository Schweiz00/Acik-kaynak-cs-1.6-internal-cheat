#pragma once
#include <cstdint>

// =========================================================================
//  CS 1.6 Steam — hw.dll offsets.
//
//  Binary:  hw.dll  MD5=a74c64de593e2533c04200c5417bd9e9
//  Base:    0x1D00000  (image base, may differ at runtime — use RVAs below)
//
//  How to use at runtime:
//      uintptr_t hw_base = (uintptr_t)GetModuleHandleA("hw.dll");
//      auto* p = reinterpret_cast<T*>(hw_base + RVA_xxx);
// =========================================================================

namespace sdk::offsets::hw {

    // -------------------------------------------------------------------------
    // gEngfuncs  —  cl_enginefunc_t table (HLSDK slot indices × 4)
    // Table base RVA: 0x136260  (abs: 0x1E36260)
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_GENGFUNCS            = 0x136260;

    // -------------------------------------------------------------------------
    // CL_CreateMove hook  (Faz 2-C)
    //
    // İki hook seçeneği:
    //   A) CALLBACK SLOT HOOK (önerilen):
    //      Slot addr (RVA_CB_CL_CREATEMOVE) üzerine kendi fonksiyon ptr'ımızı yaz.
    //      Orjinal = client.dll'in CL_CreateMove'u (CS 1.6 aimbot kancası).
    //      Çağrı imzası: void CL_CreateMove(float frametime, usercmd_t* cmd, int active)
    //
    //   B) ENGINE DISPATCHER DETOUR (opsiyonel):
    //      sub_1D0BC80 — 0x1f-byte wrapper; callback slot'u null check edip çağırır.
    //      Çağrı zinciri: sub_1D19050 (CL_Move) → sub_1D0BC80 → slot(0x2F2ED98) → client.dll CL_CreateMove
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_CB_CL_CREATEMOVE         = 0x122ED98; // cldll_func_t slot 14 (abs 0x2F2ED98)
    inline constexpr uintptr_t RVA_CL_CREATEMOVE_DISPATCHER = 0x0BC80;   // sub_1D0BC80: engine wrapper (abs 0x1D0BC80)

    // Individual function RVAs (value stored in each slot, not the slot addr)
    inline constexpr uintptr_t RVA_FN_GetPlayerInfo     = 0xAB50;    // ix 21
    inline constexpr uintptr_t RVA_FN_AngleVectors      = 0x62700;   // ix 24
    inline constexpr uintptr_t RVA_FN_GetViewAngles     = 0xC2D0;    // ix 34
    inline constexpr uintptr_t RVA_FN_SetViewAngles     = 0xC310;    // ix 35
    inline constexpr uintptr_t RVA_FN_GetMaxClients     = 0xC340;    // ix 36
    inline constexpr uintptr_t RVA_FN_GetLocalPlayer    = 0xC640;    // ix 51
    inline constexpr uintptr_t RVA_FN_GetEntityByIndex  = 0xC680;    // ix 53
    inline constexpr uintptr_t RVA_FN_GetClientTime     = 0xC6C0;    // ix 54
    inline constexpr uintptr_t RVA_FN_PM_TraceLine      = 0x6C680;   // ix 59

    // -------------------------------------------------------------------------
    // Client callback table  —  cldll_func_t  (HLSDK slot order)
    // Table base RVA: 0x122ED60  (abs: 0x2F2ED60)
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_CLDLL_FUNC_TABLE     = 0x122ED60;

    // Useful slot RVAs (value stored in each slot)
    inline constexpr uintptr_t RVA_CB_HUD_UpdateClientData = 0x122ED70; // slot addr; ptr to fn at runtime

    // HUD_AddEntity — slot 20 (table + 20*4). Motor, her entity'yi render
    // listesine eklemeden ÖNCE çağırır:
    //   int HUD_AddEntity(int type, cl_entity_t* ent, const char* modelname)
    // Chams için ideal nokta: burada yazılan rendermode/rendercolor çizime yetişir
    // (swap hook'ta yazmak çok geç — entity relink sıfırlıyor).
    // CANLI DOĞRULANDI: slot 14 = CL_CreateMove (bizim hook), slot 20 = client.dll fn.
    inline constexpr uintptr_t RVA_CB_HUD_AddEntity        = 0x122EDB0; // slot 20

    // Paket gelince yerel oyuncunun durumunu tahmine aktaran iki işlev:
    //   void HUD_TxferLocalOverrides(entity_state_t* state, const clientdata_t* client)
    //   void HUD_ProcessPlayerState(entity_state_t* dst, const entity_state_t* src)
    inline constexpr uintptr_t RVA_CB_HUD_POSTRUNCMD          = 0x122EDC4; // slot 25 (cagiran: hw+BA10)
    inline constexpr uintptr_t RVA_CB_HUD_TXFERLOCALOVERRIDES = 0x122EDCC; // slot 27
    inline constexpr uintptr_t RVA_CB_HUD_PROCESSPLAYERSTATE  = 0x122EDD0; // slot 28

    // cldll_func_t diger slotlar — tablo tabani + slot*4.
    //   Dogrulama: slot 14 (0x122ED98) ve slot 20 (0x122EDB0) canli tespit
    //   edildi; aradaki aritmetik sabit oldugu icin digerleri de kesin.
    //
    //   slot 15  CL_IsThirdPerson : int  (void)
    //   slot 16  CL_CameraOffset  : void (float* ofs)   ofs = {pitch,yaw,dist}
    //
    //   Motorun KENDI chase-cam destegi bunlari kullanir: IsThirdPerson 1
    //   dondurup CameraOffset'e mesafe yazmak "cam_command 1" ile ayni yoldur.
    inline constexpr uintptr_t RVA_CB_CL_ISTHIRDPERSON    = 0x122ED9C; // slot 15
    inline constexpr uintptr_t RVA_CB_CL_CAMERAOFFSET     = 0x122EDA0; // slot 16

    //   slot 19  V_CalcRefdef : void (ref_params_t* pparams)
    //
    //   ONEMLI: 3. sahis kamerasinin GERCEK matematigi burada.
    //   CL_IsThirdPerson / CL_CameraOffset slotlarini degistirmek yetmez:
    //   o tablo MOTORUN client.dll'i cagirdigi tablodur. client.dll kendi
    //   V_CalcRefdef'i icinde KENDI ic CL_CameraOffset'ini cagirir, yani
    //   tablo slot'undan gecmez. Sonuc: slot 15'i degistirince oyuncu
    //   modeli gorunur olur ama kamera yerinde kalir.
    //   Kamerayi gercekten tasimak icin pparams->vieworg'u burada degistiririz.
    //
    //   ref_params_t:  vieworg @0, viewangles @12, forward @24
    //   (punchangle @160 oldugu bu dosyada zaten IDA ile dogrulanmisti —
    //    layout standart, dolayisiyla vieworg/viewangles offsetleri kesin.)
    inline constexpr uintptr_t RVA_CB_V_CALCREFDEF        = 0x122EDAC; // slot 19

    namespace refparams {
        inline constexpr uintptr_t vieworg    = 0;
        inline constexpr uintptr_t viewangles = 12;
    }

    // -------------------------------------------------------------------------
    // Engine globals
    // -------------------------------------------------------------------------

    // cl_entities  — pointer-to-array stored here; deref to get array base.
    //   Usage:  cl_entity_t* ents = *(cl_entity_t**)(hw_base + RVA_CL_ENTITIES_PTR);
    //   sizeof(cl_entity_t) == 3000  (0xBB8)
    inline constexpr uintptr_t RVA_CL_ENTITIES_PTR      = 0x16CF20;

    // cl.playernum  (0-indexed; local player entity = cl_entities[playernum+1])
    // abs 0x2EFBF8C → RVA 0x11FBF8C
    inline constexpr uintptr_t RVA_CL_PLAYERNUM         = 0x11FBF8C;

    // cl.maxclients
    // abs 0x2F037C4 → RVA 0x12037C4
    inline constexpr uintptr_t RVA_CL_MAXCLIENTS        = 0x12037C4;

    // cl.viewentity  (1-indexed entity index for current view)
    // abs 0x2F037CC → RVA 0x12037CC
    inline constexpr uintptr_t RVA_CL_VIEWENTITY        = 0x12037CC;

    // cl.num_entities  (upper bound for pfnGetEntityByIndex)
    // abs 0x2D602E0 → RVA 0x10602E0
    inline constexpr uintptr_t RVA_CL_NUM_ENTITIES      = 0x10602E0;

    // cl.viewangles  — vec3_t (pitch at RVA, yaw at +4, roll at +8)
    // abs 0x2D8AEC4 → RVA 0x108AEC4
    inline constexpr uintptr_t RVA_CL_VIEWANGLES        = 0x108AEC4;

    // cl.punchangle  — vec3_t, immediately after viewangles (+12 bytes)
    // IDA verified: sub_1DC1B70 fills ref_params[160]=dword_2D8AED0 (punchangle[0])
    // abs 0x2D8AED0 → RVA 0x108AED0
    inline constexpr uintptr_t RVA_CL_PUNCHANGLE        = 0x108AED0;

    // cl.time  (double)
    // abs 0x2D8B278 → RVA 0x108B278
    inline constexpr uintptr_t RVA_CL_TIME              = 0x108B278;
    // cl.mtime[0] (double): son paketin sunucu saati. O pakette gelen her
    // oyuncunun curstate.msg_time alanı bu değere eşitlenir.
    inline constexpr uintptr_t RVA_CL_MTIME             = 0x108B268;

    // Cvar değeri (float)
    inline constexpr uintptr_t RVA_CL_UPDATERATE        = 0x139460;

    // pmove global pointer (dword_2357F88; IDA base 0x1D00000)
    //   pmove+0x24C = numphysent, pmove+0x250 = physents[] (stride 0xE0)
    //   physent+0x20 = oyuncu mu, physent+0x50 = info (entity numarasi)
    inline constexpr uintptr_t RVA_PMOVE_PTR            = 0x657F88;

    // -------------------------------------------------------------------------
    //  KOMUT SEQUENCE — weapon spread seed'inin kaynagi.
    //
    //  CL_PredictMove (sub_1D200F0) icinde kesfedildi:
    //      mov ecx, [hw+0x1059B24]   ; base sequence
    //      add ecx, eax              ; + i
    //      mov eax, ecx
    //      and eax, edx              ; seq & mask
    //      lea esi, [eax*4 + 0x2E96088]  ; &cl.commands[idx]  (stride 76)
    //      ...
    //      push ecx                  ; CL_RunUsercmd a6 = random_seed
    //
    //  Yani random_seed RASTGELE DEGIL, komut SIRA NUMARASI. Seed'i secemeyiz
    //  ama sayac 1'er arttigi icin (seed & 0xFF) 0..255 arasinda deterministik
    //  doner -> hangi tick'te ates edecegimizi secerek sacilmayi seceriz.
    //  (bkz. shared_random.h ve cheats::g.nospread_seed)
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_CL_SEQ_BASE     = 0x1059B24;
    inline constexpr uintptr_t RVA_CL_SEQ_OUTGOING = 0x1059B30;
    inline constexpr uintptr_t RVA_CL_COMMANDS     = 0x1196088;  // stride 76
    inline constexpr uintptr_t RVA_CL_SEQ_MASK     = 0x13AFCC;   // seq & [bu] = idx

    // cls.state  (5 = ca_active, i.e. fully in-game)
    // abs 0x2D59AE0 → RVA 0x1059AE0
    inline constexpr uintptr_t RVA_CLS_STATE            = 0x1059AE0;

    // cls.netchan.remote_address: bağlı sunucu. cls.netchan = hw+1059AE8; adres
    // +4'te 20 baytlık netadr_t'dir (tür, ip[4], ipx[10], port).
    inline constexpr uintptr_t RVA_CLS_SERVER_IP        = 0x1059AF0;
    inline constexpr uintptr_t RVA_CLS_SERVER_PORT      = 0x1059AFE;

    // -------------------------------------------------------------------------
    // cl_entity_t field offsets  (byte offsets within one entity slot)
    //   sizeof(entity_state_t) == 340, sizeof(cl_entity_t) == 3000
    // -------------------------------------------------------------------------
    namespace entity {
        inline constexpr uintptr_t index                = 0x000;
        inline constexpr uintptr_t player               = 0x004;
        inline constexpr uintptr_t baseline             = 0x008;
        inline constexpr uintptr_t prevstate            = 0x15C;  // 8+340
        inline constexpr uintptr_t curstate             = 0x2B0;  // 8+680
        inline constexpr uintptr_t current_position     = 0x404;  // 8+1020+4? = 1032
        inline constexpr uintptr_t ph                   = 0x408;  // 1032

        // curstate sub-fields
        inline constexpr uintptr_t curstate_origin      = 0x2C0;  // curstate+16
        inline constexpr uintptr_t curstate_angles      = 0x2CC;  // curstate+28
        inline constexpr uintptr_t curstate_modelindex  = 0x2D8;  // curstate+40
        inline constexpr uintptr_t curstate_sequence    = 0x2DC;  // curstate+44  (animation sequence)
        inline constexpr uintptr_t curstate_frame       = 0x2E0;  // curstate+48  (animation frame)

        // Render fields — binary doğrulanmış (R_DrawStudioModel'de
        // entity_base+772 = curstate+84 = renderfx, ==17 kRenderFxDeadPlayer check).
        inline constexpr uintptr_t curstate_renderamt   = 0x2FC;  // curstate+76
        inline constexpr uintptr_t curstate_renderfx    = 0x304;  // curstate+84  ✓
        inline constexpr uintptr_t curstate_movetype    = 0x308;  // curstate+88

        // entity_state_t layout'unun STANDART oldugu curstate_team = +164
        // ile dogrulandi; dolayisiyla asagidakiler de kesin:
        //   velocity @112, friction @156, gravity @160
        // Velocity el bombasi yorunge tahmini icin kritik (hem kendi
        // atisimiz hem havadaki bombalar). Ag uzerinden her zaman
        // gonderilmeyebilir -> sifirsa origin farkindan turetiyoruz.
        inline constexpr uintptr_t curstate_blending   = 0x31C;  // curstate+108, bayt[4]
        inline constexpr uintptr_t curstate_velocity   = 0x320;  // curstate+112
        inline constexpr uintptr_t curstate_friction   = 0x34C;  // curstate+156
        inline constexpr uintptr_t curstate_gravity    = 0x350;  // curstate+160

        // kRenderFxDeadPlayer sabit (HLSDK enum)
        inline constexpr int RENDERFX_DEAD_PLAYER       = 17;

        // entity_state_t offset 8: msg_time — son network güncellemesi zamanı (float)
        // round reset sonrası bayat entity tespiti için kullanılır
        inline constexpr uintptr_t curstate_msg_time    = 0x2B8;  // curstate+8

        // effects field (entity_state_t offset 60 → cl_entity_t 0x2B0+60=0x2EC)
        // EF_NODRAW = 0x80: entity tamamen gizli (spectator vs)
        inline constexpr uintptr_t curstate_effects     = 0x2EC;
        inline constexpr int EF_NODRAW                  = 0x80;

        // Player-specific curstate fields (useful for ESP)
        //   team:        1 = Terrorist (T), 2 = Counter-Terrorist (CT)
        //   health:      0–100 (dead = 0)
        //   weaponmodel: modelindex of held weapon
        //
        // BINARY DOĞRULAMASI (standard entity_state_t layout):
        //   sub_1D853B0 R_DrawPlayerModel:
        //     a2 = curstate ptr; a2+184 = gaitsequence check → gaitsequence@164+8+12=184 ✓
        //     a2+180 = weaponmodel (nonzero check) ✓
        //   sub_1D84AF0 R_DrawStudioModel:
        //     entity_base+772 = curstate+84 = renderfx; check ==17 = kRenderFxDeadPlayer ✓
        //     entity_base+764 = curstate+76 = renderamt (player idx for dead player) ✓
        //   Tüm field'lar standard HLSDK entity_state_t layout'u doğrular.
        // HLSDK entity_state_t alan sirasi (common/entity_state.h):
        //   int team;         // 164 (0xA4)
        //   int playerclass;  // 168 (0xA8)
        //   int health;       // 172 (0xAC)
        //   qboolean spectator; // 176 (0xB0)
        inline constexpr uintptr_t curstate_team        = 0x354;  // curstate+0xA4 (entity_state off 164) ✓
        inline constexpr uintptr_t curstate_playerclass = 0x358;  // curstate+0xA8 (entity_state off 168)
        inline constexpr uintptr_t curstate_health      = 0x35C;  // curstate+0xAC (entity_state off 172)
        inline constexpr uintptr_t curstate_spectator   = 0x360;  // curstate+0xB0 (entity_state off 176)
        inline constexpr uintptr_t curstate_weaponmodel = 0x364;  // curstate+0xB4 (entity_state off 180) ✓
        inline constexpr uintptr_t curstate_gaitsequence= 0x368;  // curstate+0xB8 (entity_state off 184) ✓
        // usehull: 0 = ayakta, 1 = çömelmiş (HL/CS pmove hull index)
        // basevelocity (188..199) sonrası → entity_state offset 200
        inline constexpr uintptr_t curstate_usehull     = 0x378;  // curstate+0xC8

        // Smooth/interpolated render position (most useful for ESP draw)
        inline constexpr uintptr_t origin               = 0xB48;  // 2888
        inline constexpr uintptr_t angles               = 0xB54;  // 2900
        // latched_vars_t (client.dll StudioSetupBones 0x47820'den)
        inline constexpr uintptr_t latched_prevseqblending = 0xB18;  // bayt[2]
        inline constexpr uintptr_t latched_prevframe       = 0xB38;  // float
        inline constexpr uintptr_t attachment           = 0xB60;  // 2912
        inline constexpr uintptr_t model_ptr            = 0xB94;  // 2964
    }

    // -------------------------------------------------------------------------
    // Render globals  (Faz 2-A, IDA doğrulaması)
    // -------------------------------------------------------------------------

    // bonetransform  —  float[128][3][4] bone matrix array written by R_StudioSetupBones.
    //   Each bone occupies 48 bytes (3×4 floats).
    //   Usage:  auto* bt = (float(*)[3][4])(hw_base + RVA_BONETRANSFORM);
    //           vec3_t bone_origin = { bt[i][0][3], bt[i][1][3], bt[i][2][3] };
    // abs 0x278EC40 → RVA 0xA8EC40
    inline constexpr uintptr_t RVA_BONETRANSFORM        = 0xA8EC40;

    // currententity  —  cl_entity_t* (pointer to entity currently being rendered)
    //   Set by the renderer before each studio model draw call.
    //   Usage:  cl_entity_t* ent = *(cl_entity_t**)(hw_base + RVA_CURRENTENTITY);
    // abs 0x2BC98FC → RVA 0xBC98FC
    inline constexpr uintptr_t RVA_CURRENTENTITY        = 0xBC98FC;

    // pstudiohdr  —  studiohdr_t* (header of the studio model being rendered)
    // IDA: dword_23B64E0, image base 0x1D00000 → RVA 0x6B64E0.
    // (Eski 0x3B64E0 yanlislikla 0x2000000 tabanindan hesaplanmisti;
    //  hedef adres surekli 0 donuyordu → bone yakalama hep reddediliyordu.)
    inline constexpr uintptr_t RVA_PSTUDIOHDR           = 0x6B64E0;

    // R_StudioSetupBones  —  computes bone transforms from animation data,
    //   writes results into bonetransform[]. Hook this to read bone positions.
    // abs 0x1D82A50 → RVA 0x82A50
    inline constexpr uintptr_t RVA_R_StudioSetupBones   = 0x82A50;

    // R_StudioSetupModel  —  selects the bodypart/submodel to render.
    // abs 0x1D84A70 → RVA 0x84A70
    inline constexpr uintptr_t RVA_R_StudioSetupModel   = 0x84A70;

    // R_StudioGetBoneTransform  —  returns pointer to bonetransform array.
    //   Prototype: float* R_StudioGetBoneTransform(void);
    // abs 0x1D880B0 → RVA 0x880B0
    inline constexpr uintptr_t RVA_R_StudioGetBoneTransform = 0x880B0;

    // R_DrawStudioModel  —  generic studio model render entry (all entity types).
    //   Dispatches: movetype==FOLLOW → player weapon path; else standard path.
    //   Calls R_StudioSetupModel, R_StudioSetupBones, then draw helpers.
    // abs 0x1D84AF0 → RVA 0x84AF0
    inline constexpr uintptr_t RVA_R_DrawStudioModel    = 0x84AF0;

    // R_DrawPlayerModel  —  player-specific studio model renderer.
    //   Loads "models/player/%s/%s.mdl", calls R_StudioSetupBones.
    // abs 0x1D853B0 → RVA 0x853B0
    inline constexpr uintptr_t RVA_R_DrawPlayerModel    = 0x853B0;

    // R_RenderView  —  per-eye render: sets up matrices, draws world + entities.
    //   Called once (normal) or three times (stereo) per frame from V_RenderView.
    // abs 0x1D46440 → RVA 0x46440
    inline constexpr uintptr_t RVA_R_RenderView         = 0x46440;

    // SCR_UpdateScreen  —  full frame update: begin GL, render world, HUD, swap.
    //   Called from Host_Frame_I once per frame. Good detour point for overlays.
    //   Caller chain: Host_Frame_I → sub_1D57440 → SCR_UpdateScreen
    // abs 0x1D4C2A0 → RVA 0x4C2A0
    inline constexpr uintptr_t RVA_SCR_UpdateScreen     = 0x4C2A0;

    // -------------------------------------------------------------------------
    // IAT import stubs  (Faz 2-B)
    //
    // These are the IAT slots hw.dll uses for its SDL2 / OPENGL32 calls.
    // Hook strategy: at runtime, write your function pointer over the DWORD
    // that the slot holds.
    //
    //   void** slot = (void**)(hw_base + RVA_IAT_xxx);
    //   original    = *slot;
    //   DWORD old; VirtualProtect(slot, 4, PAGE_READWRITE, &old);
    //   *slot = &MyHook;
    //   VirtualProtect(slot, 4, old, &old);
    // -------------------------------------------------------------------------

    // SDL_GL_SwapWindow  —  presents the rendered frame (IAT hook = frame end).
    //   Prototype: void SDL_GL_SwapWindow(SDL_Window* window);
    //   Hook here to draw your GL overlay BEFORE swap.
    // abs 0x1E1C318 → RVA 0x11C318
    inline constexpr uintptr_t RVA_IAT_SDL_GL_SwapWindow    = 0x11C318;

    // SDL_GL_SetSwapInterval  —  vsync control.
    // abs 0x1E1C304 → RVA 0x11C304
    inline constexpr uintptr_t RVA_IAT_SDL_GL_SetSwapInterval = 0x11C304;

    // SDL_GL_GetProcAddress  —  use at runtime to get glColor4f etc.
    //   e.g. auto glColor4f = (PFNGLCOLOR4FPROC)SDL_GL_GetProcAddress("glColor4f");
    // abs 0x1E1C2F8 → RVA 0x11C2F8
    inline constexpr uintptr_t RVA_IAT_SDL_GL_GetProcAddress = 0x11C2F8;

    // Core OpenGL draw primitives (direct IAT slots)
    // abs 0x1E1C29C → RVA 0x11C29C
    inline constexpr uintptr_t RVA_IAT_glBegin      = 0x11C29C;
    // abs 0x1E1C2A8 → RVA 0x11C2A8
    inline constexpr uintptr_t RVA_IAT_glEnd         = 0x11C2A8;
    // abs 0x1E1C2A4 → RVA 0x11C2A4
    inline constexpr uintptr_t RVA_IAT_glVertex3f    = 0x11C2A4;
    // abs 0x1E1C294 → RVA 0x11C294
    inline constexpr uintptr_t RVA_IAT_glEnable      = 0x11C294;
    // abs 0x1E1C284 → RVA 0x11C284
    inline constexpr uintptr_t RVA_IAT_glDisable     = 0x11C284;
    // abs 0x1E1C298 → RVA 0x11C298
    inline constexpr uintptr_t RVA_IAT_glBindTexture = 0x11C298;

    // Note: glColor4f is NOT in hw.dll's IAT — get it at startup via:
    //   auto glColor4f_fn = (void(*)(float,float,float,float))
    //       SDL_GL_GetProcAddress("glColor4f");

    // -------------------------------------------------------------------------
    // Pattern strings — for runtime scanning (alternative to hard RVAs)
    // -------------------------------------------------------------------------
    inline constexpr const char* PAT_CREATEMOVE         = "";   // CL_CreateMove / dispatcher
    inline constexpr const char* PAT_HUD_REDRAW         = "";   // HUD_Redraw entry

} // namespace sdk::offsets::hw

namespace sdk::offsets::client {
    inline constexpr const char* PAT_HUD_INIT           = "";

    // -------------------------------------------------------------------------
    //  r_studio_interface_t  —  OYUNCU MODELLERİNİ ÇİZEN GERÇEK ARAYÜZ.
    //
    //  ÖNEMLİ: CS 1.6'da studio rendering'i hw.dll DEĞİL client.dll yapar.
    //  Engine, client.dll'in HUD_GetStudioModelInterface ile verdiği bu struct'ı
    //  çağırır. Bu yüzden hw.dll'deki R_DrawStudioModel / R_DrawPlayerModel
    //  hook'ları hiç çağrılmadı (install ok, calls=0).
    //
    //  Struct (client.dll + 0xE9928), canlı bellek taramasıyla bulundu (tek aday):
    //      +0  int   version            = 1
    //      +4  int (*StudioDrawModel )(int flags)
    //      +8  int (*StudioDrawPlayer)(int flags, entity_state_t* pplayer)
    //
    //  Chams: +8'deki pointer'ı kendi fonksiyonumuzla değiştiriyoruz.
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_STUDIO_IFACE          = 0xE9928;

    // gHUD.m_iFOV (int). HUD_UpdateClientData (0x44A80) gHUD = client+0x121530
    // ile CHud::UpdateClientData'yi (0x56710) cagirir; 0x5676A'daki
    // "fild [esi+58h]" -> cdata->fov, yani adres 0x121530 + 0x58.
    // Dikkat: oyunda "fov" adinda bir cvar YOK (yalnizca default_fov).
    inline constexpr uintptr_t RVA_HUD_FOV               = 0x121588;
    inline constexpr uintptr_t OFF_IFACE_DRAW_MODEL      = 0x4;
    inline constexpr uintptr_t OFF_IFACE_DRAW_PLAYER     = 0x8;

    // -------------------------------------------------------------------------
    //  CStudioModelRenderer — temiz kemik yakalama icin StudioSetupBones.
    //
    //  Nesne global (client+0x12AA88; abs 0x1A2AA88), ilk alani vtable:
    //  ctor (RVA 0x477A0) vtable'ini RVA 0xCE94C'ye yazar (abs 0x19CE94C).
    //  vtable[6] (+0x18) = StudioSetupBones (RVA 0x47820).
    //
    //  NEDEN StudioSetupBones: StudioDrawPlayer döndükten SONRA global
    //  bonetransform (hw+0xA8EC40) artik OYUNCUNUN DEGILDIR. Ayni cagri
    //  icinde pplayer->weaponmodel icin StudioMergeBones calisir; silah
    //  modelinin kemik adlari (p_ak47: "Bip01 R Clavicle", ...) oyuncunun
    //  onbellek kemikleriyle eslesir ve bonetransform[silah kemik indeksi]
    //  slotlarini ezer. Ornek: bonetransform[7] (kafa hitbox kemigi
    //  "Bip01 Head") yerine "Bip01 R Clavicle" matrisi yazilir -> kafa
    //  noktasi omuz/koprucuk hizasina (dz ~+14) duser ve animasyonla oynar.
    //  Kemikler yalnizca StudioSetupBones DONUSUNDE temizdir.
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_STUDIO_OBJECT         = 0x12AA88;
    inline constexpr uintptr_t RVA_STUDIO_VTABLE         = 0xCE94C;
    inline constexpr uintptr_t RVA_STUDIO_SETUPBONES     = 0x47820;
    inline constexpr uintptr_t OFF_VT_SETUPBONES         = 0x18;   // vtable[6]

    // Nesnenin StudioSetupBones'un okuduğu alanları
    inline constexpr uintptr_t OFF_SMR_DO_INTERP         = 0x18;    // m_fDoInterp (int)
    inline constexpr uintptr_t OFF_SMR_ENTITY            = 0x30;    // m_pCurrentEntity
    inline constexpr uintptr_t OFF_SMR_PLAYER_INFO       = 0x38;    // m_pPlayerInfo
    inline constexpr uintptr_t OFF_SMR_STUDIOHDR         = 0x44;    // m_pStudioHeader
    inline constexpr uintptr_t OFF_SMR_BONES             = 0x40A8;  // m_pbonetransform, m_plighttransform
    // player_info_t
    inline constexpr uintptr_t OFF_PI_GAITSEQUENCE       = 0x17C;   // int
    inline constexpr uintptr_t OFF_PI_GAITFRAME          = 0x180;   // float
    inline constexpr uintptr_t OFF_PI_GAITYAW            = 0x184;   // float, istemcinin gövde yönü tahmini

    // -------------------------------------------------------------------------
    //  TeamInfo oyuncu takim dizisi (CClientState / extra player info).
    //
    //  TeamInfo user message handler (client RVA 0x27CB0) mesajdaki 1-based
    //  oyuncu indeksini alir, idx*0x74 ile diziye gider ve team string'ini
    //  ("CT" / "TERRORIST") yazar; kelime olarak takim:
    //      short team @ client+0x12F44A + idx*0x74   (1 = T, 2 = CT)
    //      char  str[] @ +2                           ("TERRORIST" / "CT")
    //  Model adi kullanan sunucularda ozel modeller (ndguards, cta_*, tea_*)
    //  team_from_model'da 0 donuyordu -> takim filtresi devre disi kaliyordu.
    // -------------------------------------------------------------------------
    inline constexpr uintptr_t RVA_PLAYER_TEAM_ARRAY     = 0x12F44A; // idx 1..64
    inline constexpr uintptr_t PLAYER_TEAM_STRIDE        = 0x74;
    // Aynı yapıda skor tablosunun "ölü" işareti (bayt); ScoreAttrib işleyicisi
    // (0x4AE80) yazar. Oyuncu görüş alanının dışında ölünce de gelir.
    inline constexpr uintptr_t RVA_PLAYER_DEAD_ARRAY     = 0x12F45C;
}

// =========================================================================
//  CS 1.6 — mp.dll (server game logic) offsets.
//
//  Binary:  cstrike/dlls/mp.dll  MD5=cda621ac04caef6eb083c0f1e828049a
//  Base:    0x10000000  (image base; ASLR olabilir — runtime'da RVA kullan)
//
//  SADECE listen-server (kendi host'unda) mp.dll process'e yüklenir.
//  Uzak dedicated server'a bağlıyken mp.dll client'ta YOKTUR.
// =========================================================================
namespace sdk::offsets::mp {

    // -------------------------------------------------------------------------
    // CBasePlayer::FireBullets3  (sub_100725E0)  — tüm hitscan silahların
    // ortak mermi fonksiyonu. İmza IDA'da doğrulandı:
    //   FireBullets3(this, Vector* out, dir.x,dir.y,dir.z, src.x,src.y,src.z,
    //                float flSpread(a9/arg_1C), float flDistance=8192,
    //                int iPenetration, int iBulletType, int iDamage,
    //                float flRangeMod, entvars* pev, bool bPistol, int seed)
    //
    // Gaussian spread şu iki noktada flSpread (arg_1C = [esp+0x100]) ile çarpılır:
    //   0x100727FA  fmul dword [esp+0x100]   ; v28 = y_faktör * flSpread
    //   0x10072823  fmul dword [esp+0x100]   ; v29 = x_faktör * flSpread
    //
    // Orjinal byte dizisi (her iki yerde aynı):
    //   D8 8C 24 00 01 00 00   = fmul dword ptr [esp+100h]
    //
    // Patch (st(0)'ı sıfırlar, FPU stack derinliği değişmez):
    //   D8 E0 90 90 90 90 90   = fsub st,st(0) ; nop*5
    //   → st(0) = st(0)-st(0) = 0  →  v28=v29=0  →  mermi tam dir yönüne gider.
    // -------------------------------------------------------------------------
    // DİKKAT: Bu RVA'lar IDA'da byte-byte doğrulandı. Eski 0x725FA/0x72623
    // değerleri 0x200 eksikti (FireBullets3 fonksiyonunun ortasına değil,
    // başka bir fmul'a denk geliyordu) → imza uyuşmuyor, yama sessizce
    // uygulanmıyordu. Doğru adresler fonksiyon içindeki iki fmul:
    //   0x100727FA  ve  0x10072823
    inline constexpr uintptr_t RVA_FIREBULLETS3_SPREAD_Y = 0x727FA; // abs 0x100727FA
    inline constexpr uintptr_t RVA_FIREBULLETS3_SPREAD_X = 0x72823; // abs 0x10072823

    // 7-byte imza & patch
    inline constexpr unsigned char SPREAD_ORIG[7]  = { 0xD8, 0x8C, 0x24, 0x00, 0x01, 0x00, 0x00 };
    inline constexpr unsigned char SPREAD_PATCH[7] = { 0xD8, 0xE0, 0x90, 0x90, 0x90, 0x90, 0x90 };

} // namespace sdk::offsets::mp
