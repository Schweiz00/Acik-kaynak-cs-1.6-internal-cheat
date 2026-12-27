#pragma once
// =========================================================================
//  UI katmanı — modern menü teması, özel widget'lar, sayfa düzeni.
//
//    ui_theme.cpp : palet, ImGui stili, font yükleme, vektör ikonlar,
//                   özel widget'lar (toggle, kart, satır, slider...)
//    ui_menu.cpp  : sidebar + header + sayfalar
//
//  Hiçbir ikon fontu gerekmez — tüm ikonlar ImDrawList ile vektör çizilir.
// =========================================================================
#include <imgui.h>

namespace ui {

// ------------------------------------------------------------------ palet
namespace col {
    constexpr ImU32 bg         = IM_COL32(0x10, 0x13, 0x1A, 0xFF); // pencere zemini
    constexpr ImU32 sidebar    = IM_COL32(0x0D, 0x0E, 0x13, 0xFF);
    constexpr ImU32 content    = IM_COL32(0x10, 0x13, 0x1A, 0xFF);
    constexpr ImU32 card       = IM_COL32(0x17, 0x1A, 0x23, 0xFF);
    constexpr ImU32 card_line  = IM_COL32(0x24, 0x28, 0x33, 0xFF);
    constexpr ImU32 input      = IM_COL32(0x1D, 0x21, 0x2A, 0xFF);
    constexpr ImU32 input_hov  = IM_COL32(0x27, 0x2C, 0x38, 0xFF);
    constexpr ImU32 text       = IM_COL32(0xE8, 0xEA, 0xF0, 0xFF);
    constexpr ImU32 text_dim   = IM_COL32(0x84, 0x89, 0x96, 0xFF);
    constexpr ImU32 text_faint = IM_COL32(0x5A, 0x5F, 0x6C, 0xFF);
    constexpr ImU32 accent     = IM_COL32(0x2D, 0x8C, 0xFF, 0xFF);
    constexpr ImU32 accent_lo  = IM_COL32(0x1E, 0x5A, 0xA6, 0xFF);
    constexpr ImU32 track      = IM_COL32(0x30, 0x32, 0x3F, 0xFF);
    constexpr ImU32 ok         = IM_COL32(0x34, 0xD0, 0x58, 0xFF);
    constexpr ImU32 warn       = IM_COL32(0xFF, 0xB0, 0x3A, 0xFF);
    constexpr ImU32 danger     = IM_COL32(0xF2, 0x55, 0x4B, 0xFF);
}

inline ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// ----------------------------------------------------------------- fontlar
extern ImFont* font_body;    // 15px  — normal metin
extern ImFont* font_small;   // 12px  — ipucu / rozet
extern ImFont* font_title;   // 19px  — sayfa başlığı
extern ImFont* font_brand;   // 23px  — logo yazısı

// ------------------------------------------------------------------ ikonlar
enum Icon {
    IC_LOGO, IC_AIM, IC_EYE, IC_MOVE, IC_MISC,
    IC_CONFIG, IC_PALETTE, IC_DEBUG, IC_POWER, IC_CHEVRON, IC_CHECK,
    IC_WORLD, IC_CAM, IC_NADE,
    IC_HOME, IC_GEAR, IC_SEARCH,
};
void DrawIcon(ImDrawList* dl, Icon ic, ImVec2 center, float size, ImU32 c, float th = 1.6f);

// ------------------------------------------------------------- kurulum/çizim
void init_style();            // ImGui stili + fontlar (ImGui init'inde 1 kez)
void draw_menu(bool* open);   // her frame (kapanış animasyonu bitene kadar çizer)
// Açılış/kapanış ve sayfa geçişi: ImGui::Render()'dan SONRA çağrılır, menünün
// köşe verisini ölçekler ve soldurur. Animasyon yokken hiçbir iş yapmaz.
void animate_draw_data(ImDrawData* dd);

// ------------------------------------------------------------- widget'lar
float Anim(const char* id, bool state, float speed = 14.f);

void  BeginCard(const char* title, float width = 0.f);
void  EndCard();

void  Row(const char* label, float ctrl_w, const char* hint = nullptr);
void  SectionLabel(const char* text);

// Aramadan gelinen kart/satır: görünür yere kaydırılır ve kısa süre parlar.
struct Focus { const char* card; const char* row; float left; bool scrolled; };
extern Focus g_focus;
void  FocusOn(const char* card, const char* row);

void  BoldText(ImDrawList* dl, ImVec2 p, ImU32 c, const char* text);
bool  Chip(const char* label, ImU32 dot, bool lit);   // yuvarlak özellik etiketi
float ChipWidth(const char* label);
void  KeyCap(const char* text);                       // klavye tuşu kutusu

bool  Toggle(const char* id, bool* v);
bool  MiniCheck(const char* id, bool* v, ImU32 tint);
bool  SliderF(const char* id, float* v, float mn, float mx, float w, const char* fmt = "%.2f");
bool  SliderI(const char* id, int* v, int mn, int mx, float w, const char* fmt = "%d");
bool  Dropdown(const char* id, int* v, const char* const items[], int count, float w);
void  Badge(const char* text, ImU32 c);
void  Hint(const char* text);

} // namespace ui
