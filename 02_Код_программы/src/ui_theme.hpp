#pragma once

#include "azipod_model.hpp"

#include <windows.h>
#include <objbase.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>
#include <gdiplus/gdipluspath.h>

#include <string>
#include <vector>

namespace azp_ui {

// Modern light maritime palette (clean, high-contrast, inspired by marine bridge displays)
namespace pal {
inline Gdiplus::Color Bg(241, 245, 249);         // #F1F5F9 soft slate
inline Gdiplus::Color Surface(255, 255, 255);    // #FFFFFF card
inline Gdiplus::Color SurfaceAlt(248, 250, 252); // #F8FAFC subtle row
inline Gdiplus::Color Border(226, 232, 240);     // #E2E8F0 crisp divider
inline Gdiplus::Color BorderStrong(203, 213, 225);
inline Gdiplus::Color HeaderDark(15, 41, 66);    // #0F2942 deep navy
inline Gdiplus::Color HeaderMid(23, 62, 102);    // #173E66
inline Gdiplus::Color Accent(2, 132, 199);       // #0284C7 ocean blue
inline Gdiplus::Color AccentSoft(224, 242, 254); // #E0F2FE
inline Gdiplus::Color Text(15, 23, 42);          // #0F172A
inline Gdiplus::Color TextMuted(100, 116, 139);  // #64748B
inline Gdiplus::Color TextSubtle(148, 163, 184); // #94A3B8
inline Gdiplus::Color ZoneA(16, 185, 129);       // #10B981 emerald
inline Gdiplus::Color ZoneASoft(209, 250, 229);
inline Gdiplus::Color ZoneB(245, 158, 11);       // #F59E0B amber
inline Gdiplus::Color ZoneBSoft(254, 243, 199);
inline Gdiplus::Color ZoneC(249, 115, 22);       // #F97316 orange
inline Gdiplus::Color ZoneCSoft(255, 237, 213);
inline Gdiplus::Color ZoneD(239, 68, 68);        // #EF4444 red
inline Gdiplus::Color ZoneDSoft(254, 226, 226);
inline Gdiplus::Color Shadow(26, 15, 23, 42);
} // namespace pal

struct HitBtn {
    RECT rc{};
    int id = 0;
    bool active = false;
    std::wstring label;
    bool accent = false;
    bool danger = false;
};

void add_round_rect(Gdiplus::GraphicsPath& path, Gdiplus::REAL x, Gdiplus::REAL y,
                    Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r);
void fill_card(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
               Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r = 12.0f,
               bool shadow = true);
void fill_round_rect(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                     Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r,
                     const Gdiplus::Color& fill, const Gdiplus::Color* stroke = nullptr,
                     Gdiplus::REAL stroke_w = 1.0f);
void draw_text(Gdiplus::Graphics& g, const std::wstring& s, const Gdiplus::Font& f,
               const Gdiplus::RectF& rc, const Gdiplus::Color& c,
               Gdiplus::StringAlignment halign = Gdiplus::StringAlignmentNear,
               Gdiplus::StringAlignment valign = Gdiplus::StringAlignmentCenter,
               bool wrap = false);
void draw_pill(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
               Gdiplus::REAL w, Gdiplus::REAL h, const std::wstring& text,
               const Gdiplus::Color& bg, const Gdiplus::Color& fg, float font_px = 11.0f);
void draw_progress_bar(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                       Gdiplus::REAL w, Gdiplus::REAL h, double frac,
                       const Gdiplus::Color& fill_col);
void draw_kpi_card(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                   Gdiplus::REAL w, Gdiplus::REAL h,
                   const std::wstring& label, const std::wstring& value,
                   const std::wstring& sub, const Gdiplus::Color& accent,
                   float scale);

Gdiplus::Color zone_col(const std::string& z);
Gdiplus::Color zone_soft_col(const std::string& z);
std::wstring zone_name_ru(const std::string& z);
std::wstring u8w(const std::string& s);
std::wstring fmt_d(double v, int prec);

// Detailed Azipod vector artwork renderers
void draw_azipod_side_cutaway(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                              Gdiplus::REAL w, Gdiplus::REAL h,
                              const std::wstring& side_title,
                              const azp::AuxTelemetry& aux,
                              const std::string& z1, const std::string& z2,
                              const std::string& z3, const std::string& z4,
                              double anim_phase, float scale,
                              bool is_stbd = false, int highlight_node = -1,
                              const std::wstring& highlight_label = L"");

void draw_azipod_top_compass(Gdiplus::Graphics& g, Gdiplus::REAL cx, Gdiplus::REAL cy,
                             Gdiplus::REAL rad, const std::wstring& title,
                             const azp::AuxTelemetry& aux,
                             const std::string& worst_zone, double rms_vel,
                             double health_pct, float scale);

// Main page renderers (drawn directly into backbuffer)
void render_monitoring_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale, double anim_phase);
void render_sensors_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale, double anim_phase);
void render_thrusters_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale, double anim_phase);
void render_plots_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale);
void render_files_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale);
void render_help_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale);

} // namespace azp_ui
