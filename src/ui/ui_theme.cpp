// =========================================================================
//  UI teması: palet → ImGui stili, font yükleme, vektör ikonlar,
//  ve menüde kullanılan özel widget'lar.
//
//  Tasarım kuralları:
//    * Satır yüksekliği sabit 30px, kontroller 22px ve dikey ortalı.
//    * Tüm kontroller yumuşak (lerp) animasyonlu — Anim() ile.
//    * İkonlar fontsuz, ImDrawList ile -1..1 normalize uzayda çizilir.
// =========================================================================
#include "ui.h"

#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui {

ImFont* font_body  = nullptr;
ImFont* font_small = nullptr;
ImFont* font_title = nullptr;
ImFont* font_brand = nullptr;

Focus g_focus = {};

// =========================================================================
//  Yardımcılar
// =========================================================================
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static inline ImU32 lerp_col(ImU32 a, ImU32 b, float t) {
    ImVec4 A = v4(a), B = v4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(
        lerpf(A.x, B.x, t), lerpf(A.y, B.y, t),
        lerpf(A.z, B.z, t), lerpf(A.w, B.w, t)));
}

// -1..1 normalize koordinat → ekran noktası
static inline ImVec2 PT(ImVec2 c, float s, float x, float y) {
    return ImVec2(c.x + x * s, c.y + y * s);
}

float Anim(const char* id, bool state, float speed) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    ImGuiID k = ImGui::GetID(id);
    float target = state ? 1.f : 0.f;
    float cur = st->GetFloat(k, target);
    float step = ImGui::GetIO().DeltaTime * speed;
    if (step > 1.f) step = 1.f;
    cur += (target - cur) * step;
    if (fabsf(cur - target) < 0.002f) cur = target;
    st->SetFloat(k, cur);
    return cur;
}

// Aynı widget için ikinci bir animasyon kanalı (hover vb.)
static float anim_key(ImGuiID k, bool state, float speed) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float target = state ? 1.f : 0.f;
    float cur = st->GetFloat(k, target);
    float step = ImGui::GetIO().DeltaTime * speed;
    if (step > 1.f) step = 1.f;
    cur += (target - cur) * step;
    if (fabsf(cur - target) < 0.002f) cur = target;
    st->SetFloat(k, cur);
    return cur;
}

// =========================================================================
//  İkonlar — hepsi -1..1 kutusunda tanımlı, `size` yarı-genişlik.
// =========================================================================
void DrawIcon(ImDrawList* dl, Icon ic, ImVec2 c, float s, ImU32 col, float th)
{
    switch (ic) {
    case IC_LOGO: {
        ImVec2 sh[6] = {
            PT(c,s, 0.f,-0.95f), PT(c,s, 0.85f,-0.52f), PT(c,s, 0.85f, 0.25f),
            PT(c,s, 0.f, 0.95f), PT(c,s,-0.85f, 0.25f), PT(c,s,-0.85f,-0.52f),
        };
        dl->AddConvexPolyFilled(sh, 6, col);
        break;
    }
    case IC_AIM:
        dl->AddCircle(c, s * 0.74f, col, 32, th);
        dl->AddLine(PT(c,s, 0.f,-1.05f), PT(c,s, 0.f,-0.50f), col, th);
        dl->AddLine(PT(c,s, 0.f, 0.50f), PT(c,s, 0.f, 1.05f), col, th);
        dl->AddLine(PT(c,s,-1.05f, 0.f), PT(c,s,-0.50f, 0.f), col, th);
        dl->AddLine(PT(c,s, 0.50f, 0.f), PT(c,s, 1.05f, 0.f), col, th);
        dl->AddCircle(c, s * 0.26f, col, 14, th);
        break;

    case IC_EYE:
        dl->AddBezierQuadratic(PT(c,s,-1.f,0.f), PT(c,s,0.f,-0.95f),
                               PT(c,s, 1.f,0.f), col, th, 20);
        dl->AddBezierQuadratic(PT(c,s, 1.f,0.f), PT(c,s,0.f, 0.95f),
                               PT(c,s,-1.f,0.f), col, th, 20);
        dl->AddCircle(c, s * 0.33f, col, 16, th);
        dl->AddCircleFilled(c, s * 0.13f, col, 10);
        break;

    case IC_MOVE:
        dl->AddCircleFilled(PT(c,s, 0.18f,-0.66f), s * 0.21f, col, 14);
        dl->AddLine(PT(c,s, 0.12f,-0.42f), PT(c,s,-0.04f, 0.08f), col, th);
        dl->AddLine(PT(c,s,-0.04f, 0.08f), PT(c,s,-0.56f, 0.44f), col, th);
        dl->AddLine(PT(c,s,-0.04f, 0.08f), PT(c,s, 0.32f, 0.44f), col, th);
        dl->AddLine(PT(c,s, 0.32f, 0.44f), PT(c,s, 0.26f, 0.92f), col, th);
        dl->AddLine(PT(c,s, 0.04f,-0.30f), PT(c,s, 0.58f,-0.12f), col, th);
        dl->AddLine(PT(c,s, 0.04f,-0.26f), PT(c,s,-0.50f,-0.44f), col, th);
        break;

    case IC_MISC: {
        const float ys[3] = { -0.54f, 0.f, 0.54f };
        const float kx[3] = {  0.30f,-0.34f, 0.48f };
        for (int i = 0; i < 3; ++i) {
            dl->AddLine(PT(c,s,-0.92f, ys[i]), PT(c,s, 0.92f, ys[i]), col, th);
            dl->AddCircleFilled(PT(c,s, kx[i], ys[i]), s * 0.18f, col, 12);
        }
        break;
    }
    case IC_CONFIG:
        dl->AddRect(PT(c,s,-0.62f,-0.9f), PT(c,s, 0.62f, 0.9f), col,
                    s * 0.18f, 0, th);
        for (int i = -1; i <= 1; ++i)
            dl->AddLine(PT(c,s,-0.32f, i * 0.36f), PT(c,s, 0.32f, i * 0.36f), col, th);
        break;

    case IC_PALETTE:
        dl->AddRect(PT(c,s,-0.92f,-0.72f), PT(c,s, 0.92f, 0.72f), col,
                    s * 0.16f, 0, th);
        dl->AddLine(PT(c,s,-0.92f,-0.34f), PT(c,s, 0.92f,-0.34f), col, th);
        for (int i = 0; i < 3; ++i)
            dl->AddCircleFilled(PT(c,s,-0.70f + i * 0.20f, -0.53f), s * 0.07f, col, 8);
        break;

    case IC_DEBUG:
        dl->AddCircle(PT(c,s, 0.f, 0.14f), s * 0.46f, col, 20, th);
        dl->AddCircle(PT(c,s, 0.f,-0.48f), s * 0.21f, col, 14, th);
        dl->AddLine(PT(c,s,-0.12f,-0.66f), PT(c,s,-0.34f,-0.95f), col, th);
        dl->AddLine(PT(c,s, 0.12f,-0.66f), PT(c,s, 0.34f,-0.95f), col, th);
        for (int i = 0; i < 3; ++i) {
            float y = -0.12f + i * 0.28f;
            dl->AddLine(PT(c,s,-0.44f, y), PT(c,s,-0.92f, y - 0.1f), col, th);
            dl->AddLine(PT(c,s, 0.44f, y), PT(c,s, 0.92f, y - 0.1f), col, th);
        }
        break;

    case IC_POWER:
        dl->PathArcTo(c, s * 0.68f, -0.95f, 4.09f, 28);
        dl->PathStroke(col, 0, th);
        dl->AddLine(PT(c,s, 0.f,-0.98f), PT(c,s, 0.f,-0.16f), col, th);
        break;

    case IC_CHEVRON: {
        ImVec2 p[3] = { PT(c,s,-1.f,-0.45f), PT(c,s, 0.f, 0.45f), PT(c,s, 1.f,-0.45f) };
        dl->AddPolyline(p, 3, col, 0, th);
        break;
    }
    case IC_WORLD:
        dl->AddCircle(c, s * 0.88f, col, 24, th);
        dl->AddLine(PT(c,s,-0.88f, 0.f), PT(c,s, 0.88f, 0.f), col, th);
        dl->AddBezierQuadratic(PT(c,s, 0.f,-0.88f), PT(c,s,-0.62f, 0.f),
                               PT(c,s, 0.f, 0.88f), col, th, 16);
        dl->AddBezierQuadratic(PT(c,s, 0.f,-0.88f), PT(c,s, 0.62f, 0.f),
                               PT(c,s, 0.f, 0.88f), col, th, 16);
        break;

    case IC_CAM:
        dl->AddRect(PT(c,s,-0.92f,-0.42f), PT(c,s, 0.30f, 0.52f), col,
                    s * 0.16f, 0, th);
        dl->AddLine(PT(c,s, 0.34f,-0.16f), PT(c,s, 0.92f,-0.46f), col, th);
        dl->AddLine(PT(c,s, 0.34f, 0.26f), PT(c,s, 0.92f, 0.56f), col, th);
        dl->AddLine(PT(c,s, 0.92f,-0.46f), PT(c,s, 0.92f, 0.56f), col, th);
        dl->AddCircleFilled(PT(c,s,-0.40f, 0.05f), s * 0.17f, col, 12);
        break;

    case IC_NADE:
        dl->AddCircle(PT(c,s, 0.f, 0.22f), s * 0.62f, col, 20, th);
        dl->AddRect(PT(c,s,-0.26f,-0.72f), PT(c,s, 0.26f,-0.38f), col,
                    s * 0.10f, 0, th);
        dl->AddLine(PT(c,s, 0.20f,-0.62f), PT(c,s, 0.72f,-0.86f), col, th);
        break;

    case IC_HOME: {
        ImVec2 roof[3] = { PT(c,s,-0.95f,-0.02f), PT(c,s, 0.f,-0.92f), PT(c,s, 0.95f,-0.02f) };
        dl->AddTriangleFilled(roof[0], roof[1], roof[2], col);
        dl->AddRectFilled(PT(c,s,-0.68f,-0.10f), PT(c,s,-0.20f, 0.85f), col, s * 0.10f);
        dl->AddRectFilled(PT(c,s, 0.20f,-0.10f), PT(c,s, 0.68f, 0.85f), col, s * 0.10f);
        dl->AddRectFilled(PT(c,s,-0.30f,-0.10f), PT(c,s, 0.30f, 0.25f), col);
        break;
    }
    case IC_GEAR: {
        // 8 dişli çark: dış yarıçap iki değer arasında yumuşak salınır.
        const int N = 64;
        for (int i = 0; i < N; ++i) {
            float a = (float)i / N * 6.2831853f;
            float w = cosf(a * 8.f) * 2.2f;
            w = w > 1.f ? 1.f : (w < -1.f ? -1.f : w);
            float r = s * (0.84f + 0.12f * w);
            dl->PathLineTo(ImVec2(c.x + cosf(a) * r, c.y + sinf(a) * r));
        }
        dl->PathStroke(col, ImDrawFlags_Closed, th);
        dl->AddCircle(c, s * 0.34f, col, 20, th);
        break;
    }
    case IC_SEARCH:
        dl->AddCircle(PT(c,s,-0.18f,-0.18f), s * 0.62f, col, 24, th);
        dl->AddLine(PT(c,s, 0.28f, 0.28f), PT(c,s, 0.88f, 0.88f), col, th);
        break;

    case IC_CHECK: {
        ImVec2 p[3] = { PT(c,s,-0.85f, 0.02f), PT(c,s,-0.22f, 0.62f), PT(c,s, 0.85f,-0.60f) };
        dl->AddPolyline(p, 3, col, 0, th);
        break;
    }
    }
}

// =========================================================================
//  Font + stil
// =========================================================================
static ImFont* load_font(const char* path, float px, const ImWchar* ranges) {
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return nullptr;
    ImFontConfig cfg;
    cfg.OversampleH = 3;
    cfg.OversampleV = 2;
    cfg.PixelSnapH  = true;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    ImFont* f = atlas->AddFontFromFileTTF(path, px, &cfg, ranges);

    // Ana yazı tipinde bulunmayan işaretler (∞ gibi) Segoe UI'dan tamamlanır.
    const char* fallback = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (f && GetFileAttributesA(fallback) != INVALID_FILE_ATTRIBUTES) {
        static const ImWchar extra[] = { 0x2010, 0x203A, 0x221E, 0x221E, 0 };
        cfg.MergeMode = true;
        atlas->AddFontFromFileTTF(fallback, px, &cfg, extra);
    }
    return f;
}

void init_style()
{
    ImGuiIO& io = ImGui::GetIO();

    // Türkçe: Latin-1 + Latin Extended-A (ı ş ğ İ Ş Ğ)
    static const ImWchar ranges[] = { 0x0020, 0x00FF, 0x0100, 0x017F, 0 };

    // Bahnschrift Windows 10/11 ile gelir; yoksa Segoe UI.
    const char* face = "C:\\Windows\\Fonts\\bahnschrift.ttf";
    if (GetFileAttributesA(face) == INVALID_FILE_ATTRIBUTES)
        face = "C:\\Windows\\Fonts\\segoeui.ttf";

    font_body  = load_font(face, 15.f, ranges);
    font_small = load_font(face, 12.f, ranges);
    font_title = load_font(face, 19.f, ranges);
    font_brand = load_font(face, 23.f, ranges);

    if (!font_body)  font_body  = io.Fonts->AddFontDefault();
    if (!font_small) font_small = font_body;
    if (!font_title) font_title = font_body;
    if (!font_brand) font_brand = font_body;
    io.FontDefault = font_body;

    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 10.f;
    s.ChildRounding     = 8.f;
    s.FrameRounding     = 6.f;
    s.PopupRounding     = 8.f;
    s.GrabRounding      = 6.f;
    s.ScrollbarRounding = 8.f;
    s.WindowBorderSize  = 0.f;
    s.ChildBorderSize   = 1.f;
    s.FrameBorderSize   = 0.f;
    s.PopupBorderSize   = 1.f;
    s.WindowPadding     = ImVec2(0.f, 0.f);
    s.FramePadding      = ImVec2(10.f, 5.f);
    s.ItemSpacing       = ImVec2(8.f, 8.f);
    s.ItemInnerSpacing  = ImVec2(6.f, 6.f);
    s.ScrollbarSize     = 6.f;
    s.WindowTitleAlign  = ImVec2(0.f, 0.5f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]            = v4(col::bg);
    c[ImGuiCol_ChildBg]             = v4(col::card);
    c[ImGuiCol_PopupBg]             = v4(IM_COL32(0x17,0x1A,0x23,0xFC));
    c[ImGuiCol_Border]              = v4(col::card_line);
    c[ImGuiCol_Text]                = v4(col::text);
    c[ImGuiCol_TextDisabled]        = v4(col::text_dim);
    c[ImGuiCol_FrameBg]             = v4(col::input);
    c[ImGuiCol_FrameBgHovered]      = v4(col::input_hov);
    c[ImGuiCol_FrameBgActive]       = v4(col::input_hov);
    c[ImGuiCol_Header]              = v4(IM_COL32(0x2D,0x8C,0xFF,0x3A));
    c[ImGuiCol_HeaderHovered]       = v4(IM_COL32(0x2D,0x8C,0xFF,0x28));
    c[ImGuiCol_HeaderActive]        = v4(IM_COL32(0x2D,0x8C,0xFF,0x55));
    c[ImGuiCol_Button]              = v4(col::input);
    c[ImGuiCol_ButtonHovered]       = v4(col::input_hov);
    c[ImGuiCol_ButtonActive]        = v4(col::accent_lo);
    c[ImGuiCol_SliderGrab]          = v4(col::accent);
    c[ImGuiCol_SliderGrabActive]    = v4(col::accent);
    c[ImGuiCol_ScrollbarBg]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]       = v4(col::track);
    c[ImGuiCol_ScrollbarGrabHovered]= v4(col::input_hov);
    c[ImGuiCol_ScrollbarGrabActive] = v4(col::accent_lo);
    c[ImGuiCol_Separator]           = v4(col::card_line);
    c[ImGuiCol_CheckMark]           = v4(col::accent);
    c[ImGuiCol_TextSelectedBg]      = v4(IM_COL32(0x2D,0x8C,0xFF,0x60));
    c[ImGuiCol_ResizeGrip]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered]   = v4(col::track);
    c[ImGuiCol_ResizeGripActive]    = v4(col::accent);
}

// =========================================================================
//  Satır düzeni — etiket solda, kontrol sağda, ikisi de dikey ortalı.
// =========================================================================
static constexpr float ROW_H  = 30.f;   // satır yüksekliği
static constexpr float CTRL_H = 22.f;   // kontrol yüksekliği

static float g_row_top = 0.f;
static bool  g_in_row  = false;

// Kontrol çizmeden hemen önce: satır içindeyse dikey ortala.
static void row_center(float h) {
    if (!g_in_row) return;
    ImGui::SetCursorPosY(g_row_top + (ROW_H - h) * 0.5f);
    g_in_row = false;
}

// --------------------------------------------------- aramadan gelen vurgu
static const char* g_cur_card = "";

void FocusOn(const char* card, const char* row) { g_focus = { card, row, 1.6f, false }; }

// Hedef buysa görünür yere kaydır ve arkasına sönen bir vurgu çiz.
static void focus_mark(ImVec2 a, ImVec2 b) {
    if (!g_focus.scrolled) {
        ImGui::SetScrollHereY(0.35f);
        g_focus.scrolled = true;
    }
    float k = g_focus.left / 1.6f;
    ImVec4 f = v4(col::accent);
    f.w = 0.22f * k;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, ImGui::ColorConvertFloat4ToU32(f), 6.f);
    f.w = 0.80f * k;
    dl->AddRect(a, b, ImGui::ColorConvertFloat4ToU32(f), 6.f, 0, 1.f);
}

void Row(const char* label, float ctrl_w, const char* hint)
{
    g_row_top = ImGui::GetCursorPosY();
    g_in_row  = true;

    if (g_focus.left > 0.f && g_focus.row &&
        strcmp(g_focus.card, g_cur_card) == 0 && strcmp(g_focus.row, label) == 0) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        focus_mark(ImVec2(p.x - 6.f, p.y),
                   ImVec2(p.x + ImGui::GetContentRegionAvail().x + 6.f, p.y + ROW_H));
    }

    // Satırın yüksekliğini sabitler: kontrol ne kadar küçük olursa olsun ROW_H.
    ImGui::Dummy(ImVec2(0.f, ROW_H));
    ImGui::SameLine(0.f, 0.f);
    ImGui::SetCursorPosY(g_row_top + (ROW_H - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::TextUnformatted(label);

    if (hint && *hint) {
        ImGui::SameLine(0.f, 6.f);
        ImGui::SetCursorPosY(g_row_top + (ROW_H - ImGui::GetTextLineHeight()) * 0.5f);
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float r = 6.f;
        ImVec2 cc(p.x + r, p.y + ImGui::GetTextLineHeight() * 0.5f);
        ImGui::Dummy(ImVec2(r * 2.f, ImGui::GetTextLineHeight()));
        bool hv = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImU32 hc = hv ? col::accent : col::text_faint;
        dl->AddCircle(cc, r, hc, 16, 1.f);
        ImGui::PushFont(font_small);
        ImVec2 qs = ImGui::CalcTextSize("?");
        dl->AddText(ImVec2(cc.x - qs.x * 0.5f, cc.y - qs.y * 0.5f), hc, "?");
        if (hv) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f, 8.f));
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(280.f);
            ImGui::TextUnformatted(hint);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
            ImGui::PopStyleVar();
        }
        ImGui::PopFont();
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetContentRegionMax().x - ctrl_w);
    ImGui::SetCursorPosY(g_row_top + (ROW_H - CTRL_H) * 0.5f);
}

void SectionLabel(const char* text) {
    ImGui::Dummy(ImVec2(0.f, 2.f));
    ImGui::PushFont(font_small);
    ImGui::PushStyleColor(ImGuiCol_Text, v4(col::text_faint));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.f, 1.f));
}

void Hint(const char* text) {
    ImGui::PushFont(font_small);
    ImGui::PushStyleColor(ImGuiCol_Text, v4(col::text_faint));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void Badge(const char* text, ImU32 c) {
    ImGui::PushFont(font_small);
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 p  = ImGui::GetCursorScreenPos();
    float w = ts.x + 14.f, h = ts.y + 6.f;
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 f = v4(c); f.w = 0.16f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h),
                      ImGui::ColorConvertFloat4ToU32(f), h * 0.5f);
    dl->AddText(ImVec2(p.x + 7.f, p.y + 3.f), c, text);
    ImGui::PopFont();
}

// =========================================================================
//  Kart — yuvarlak köşeli panel, başlıkta vurgu noktası.
// =========================================================================
void BeginCard(const char* title, float width)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(col::card));
    ImGui::PushStyleColor(ImGuiCol_Border,  v4(col::card_line));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,   8.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,   ImVec2(14.f, 12.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,     ImVec2(8.f, 0.f));

    ImGui::BeginChild(title, ImVec2(width, 0.f),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    g_cur_card = title;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (g_focus.left > 0.f && !g_focus.row && strcmp(g_focus.card, title) == 0) {
        ImVec2 a = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
        focus_mark(ImVec2(a.x + 1.f, a.y + 1.f), ImVec2(a.x + sz.x - 1.f, a.y + sz.y - 1.f));
    }

    if (strncmp(title, "##", 2) == 0) return;   // başlıksız kart

    // başlık + kartın sol kenarına yapışık vurgu çubuğu
    ImVec2 p = ImGui::GetCursorScreenPos();
    float  h = ImGui::GetTextLineHeight();
    float  x = ImGui::GetWindowPos().x;
    dl->AddRectFilled(ImVec2(x, p.y - 1.f), ImVec2(x + 3.f, p.y + h + 1.f), col::accent, 1.5f);
    BoldText(dl, ImVec2(p.x - 2.f, p.y), col::text, title);
    ImGui::Dummy(ImVec2(0.f, h + 8.f));
}

void EndCard() {
    ImGui::EndChild();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    ImGui::Dummy(ImVec2(0.f, 2.f));   // + ItemSpacing 8 = kartlar arası 10px
}

// =========================================================================
//  Küçük çizim parçaları
// =========================================================================
void BoldText(ImDrawList* dl, ImVec2 p, ImU32 c, const char* text) {
    dl->AddText(p, c, text);
    dl->AddText(ImVec2(p.x + 0.4f, p.y), c, text);
}

static constexpr float CHIP_H = 27.f;

float ChipWidth(const char* label) { return ImGui::CalcTextSize(label).x + 34.f; }

bool Chip(const char* label, ImU32 dot, bool lit)
{
    ImVec2 p = ImGui::GetCursorScreenPos();
    float  w = ChipWidth(label);
    bool   clicked = ImGui::InvisibleButton(label, ImVec2(w, CHIP_H));
    ImGuiID k = ImGui::GetID(label);
    float hv = anim_key(k, ImGui::IsItemHovered(), 16.f);
    float on = anim_key(k ^ 0x9E3779B9u, lit, 12.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 e(p.x + w, p.y + CHIP_H);
    dl->AddRectFilled(p, e, lerp_col(col::input, col::input_hov, hv), CHIP_H * 0.5f);
    dl->AddRect(p, e, lerp_col(col::card_line, dot, on * 0.55f), CHIP_H * 0.5f, 0, 1.f);
    ImVec2 dc(p.x + 13.f, p.y + CHIP_H * 0.5f);
    if (on > 0.01f) {
        ImVec4 g = v4(dot); g.w = 0.25f * on;
        dl->AddCircleFilled(dc, 6.f, ImGui::ColorConvertFloat4ToU32(g), 16);
    }
    dl->AddCircleFilled(dc, 3.5f, dot, 12);
    dl->AddText(ImVec2(p.x + 23.f, p.y + (CHIP_H - ImGui::GetTextLineHeight()) * 0.5f),
                lerp_col(col::text_dim, col::text, on > hv ? on : hv), label);
    return clicked;
}

void KeyCap(const char* text)
{
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 p  = ImGui::GetCursorScreenPos();
    const float w = ts.x + 12.f, h = 21.f;
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), col::sidebar, 4.f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), col::track, 4.f, 0, 1.f);
    dl->AddText(ImVec2(p.x + 6.f, p.y + (h - ts.y) * 0.5f), col::text, text);
}

// =========================================================================
//  Toggle — animasyonlu hap anahtar.
// =========================================================================
bool Toggle(const char* id, bool* v)
{
    row_center(CTRL_H);
    const float w = 30.f, h = 16.f;

    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(w, CTRL_H));   // tıklama alanı çizimden yüksek
    p.y += (CTRL_H - h) * 0.5f;
    bool changed = false;
    if (ImGui::IsItemClicked()) { *v = !*v; changed = true; }

    ImGuiID k = ImGui::GetID(id);
    float t   = anim_key(k, *v, 16.f);
    float hv  = anim_key(k ^ 0x9E3779B9u, ImGui::IsItemHovered(), 16.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h),
                      lerp_col(lerp_col(col::track, col::input_hov, hv * 0.5f), col::accent, t),
                      h * 0.5f);
    if (hv > 0.01f)
        dl->AddRect(p, ImVec2(p.x + w, p.y + h),
                    IM_COL32(255, 255, 255, (int)(38 * hv)), h * 0.5f, 0, 1.f);

    float cx = lerpf(p.x + h * 0.5f, p.x + w - h * 0.5f, t);
    dl->AddCircleFilled(ImVec2(cx, p.y + h * 0.5f), 5.5f, IM_COL32(0xFF,0xFF,0xFF,0xFF), 20);
    return changed;
}

// =========================================================================
//  Mini onay kutusu — T / CT yanındaki küçük kareler.
// =========================================================================
bool MiniCheck(const char* id, bool* v, ImU32 tint)
{
    row_center(CTRL_H);
    const float sz = 16.f;
    ImVec2 p = ImGui::GetCursorScreenPos();
    p.y += (CTRL_H - sz) * 0.5f;

    ImGui::SetCursorScreenPos(p);
    ImGui::InvisibleButton(id, ImVec2(sz, sz));
    bool changed = false;
    if (ImGui::IsItemClicked()) { *v = !*v; changed = true; }

    ImGuiID k = ImGui::GetID(id);
    float t  = anim_key(k, *v, 18.f);
    bool  hv = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 e(p.x + sz, p.y + sz);
    dl->AddRectFilled(p, e, lerp_col(col::input, tint, t), 4.f);
    dl->AddRect(p, e, hv ? tint : col::card_line, 4.f, 0, 1.2f);
    if (t > 0.05f) {
        ImVec4 w = v4(IM_COL32(0xFF,0xFF,0xFF,0xFF)); w.w = t;
        DrawIcon(dl, IC_CHECK, ImVec2(p.x + sz * 0.5f, p.y + sz * 0.5f), sz * 0.33f,
                 ImGui::ColorConvertFloat4ToU32(w), 1.8f);
    }
    return changed;
}

// =========================================================================
//  Slider — ince ray + yuvarlak tutamak + sağda değer.
// =========================================================================
static bool slider_core(const char* id, float* v, float mn, float mx,
                        float w, const char* txt)
{
    row_center(CTRL_H);
    const float h = CTRL_H;
    const float val_w = 44.f;
    float tw = w - val_w;          // ray genişliği
    if (tw < 40.f) tw = 40.f;

    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(tw, h));
    bool changed = false;

    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        float t = (ImGui::GetIO().MousePos.x - p.x) / (tw > 1.f ? tw : 1.f);
        t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
        float nv = mn + t * (mx - mn);
        if (nv != *v) { *v = nv; changed = true; }
    }

    float t = (mx > mn) ? (*v - mn) / (mx - mn) : 0.f;
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);

    ImGuiID k = ImGui::GetID(id);
    float hv = anim_key(k, ImGui::IsItemHovered() || ImGui::IsItemActive(), 16.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float cy = p.y + h * 0.5f;
    dl->AddRectFilled(ImVec2(p.x, cy - 2.f), ImVec2(p.x + tw, cy + 2.f), col::track, 2.f);
    dl->AddRectFilled(ImVec2(p.x, cy - 2.f), ImVec2(p.x + tw * t, cy + 2.f),
                      col::accent, 2.f);

    float kx = p.x + tw * t;
    float kr = 5.5f + hv * 1.f;
    ImVec4 gl = v4(col::accent); gl.w = 0.28f * hv;
    if (hv > 0.01f)
        dl->AddCircleFilled(ImVec2(kx, cy), kr + 4.f,
                            ImGui::ColorConvertFloat4ToU32(gl), 20);
    dl->AddCircleFilled(ImVec2(kx, cy), kr, IM_COL32(0xFF,0xFF,0xFF,0xFF), 20);

    // değer
    ImGui::PushFont(font_small);
    ImVec2 ts = ImGui::CalcTextSize(txt);
    dl->AddText(ImVec2(p.x + tw + (val_w - ts.x) - 2.f, cy - ts.y * 0.5f),
                col::text_dim, txt);
    ImGui::PopFont();
    return changed;
}

bool SliderF(const char* id, float* v, float mn, float mx, float w, const char* fmt) {
    char buf[32];
    snprintf(buf, sizeof(buf), fmt, *v);
    return slider_core(id, v, mn, mx, w, buf);
}

bool SliderI(const char* id, int* v, int mn, int mx, float w, const char* fmt) {
    float f = (float)*v;
    char buf[32];
    snprintf(buf, sizeof(buf), fmt, *v);
    bool ch = slider_core(id, &f, (float)mn, (float)mx, w, buf);
    if (ch) {
        int nv = (int)floorf(f + 0.5f);   // negatif aralıkta da doğru yuvarla
        if (nv < mn) nv = mn;
        if (nv > mx) nv = mx;
        if (nv != *v) { *v = nv; return true; }
        return false;
    }
    return false;
}

// =========================================================================
//  Dropdown — özel çizim + ImGui popup.
// =========================================================================
bool Dropdown(const char* id, int* v, const char* const items[], int count, float w)
{
    row_center(CTRL_H);
    const float h = CTRL_H;
    ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::PushID(id);
    ImGui::InvisibleButton("##dd", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked()) ImGui::OpenPopup("##ddpop");

    ImGuiID k  = ImGui::GetID("##dd");
    float   hv = anim_key(k, hovered, 16.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h),
                      lerp_col(col::input, col::input_hov, hv), 6.f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h),
                lerp_col(col::card_line, col::accent, hv * 0.8f), 6.f, 0, 1.f);

    const char* cur = (*v >= 0 && *v < count) ? items[*v] : "-";
    dl->PushClipRect(ImVec2(p.x + 4.f, p.y), ImVec2(p.x + w - 20.f, p.y + h), true);
    dl->AddText(ImVec2(p.x + 10.f, p.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
                col::text, cur);
    dl->PopClipRect();
    DrawIcon(dl, IC_CHEVRON, ImVec2(p.x + w - 12.f, p.y + h * 0.5f), 4.5f,
             col::text_dim, 1.5f);

    bool changed = false;
    ImGui::SetNextWindowPos(ImVec2(p.x, p.y + h + 4.f));
    ImGui::SetNextWindowSize(ImVec2(w, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.f, 5.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,   ImVec2(4.f, 2.f));
    if (ImGui::BeginPopup("##ddpop")) {
        for (int i = 0; i < count; ++i) {
            bool sel = (i == *v);
            if (ImGui::Selectable(items[i], sel, 0, ImVec2(0.f, 22.f))) {
                *v = i;
                changed = true;
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return changed;
}

} // namespace ui
