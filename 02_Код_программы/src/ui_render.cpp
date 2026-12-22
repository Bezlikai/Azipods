#include "ui_state.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace azp_ui {

std::wstring u8w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring fmt_d(double v, int prec) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

COLORREF zone_color(const std::string& z) {
    if (z == "A") return CLR_ZONE_A;
    if (z == "B") return CLR_ZONE_B;
    if (z == "C") return CLR_ZONE_C;
    return CLR_ZONE_D;
}

void update_status_bar() {
    if (!g_ui.hStatus) return;
    std::wstring txt = g_ui.burstRunning
        ? (L"Выполняется 10-сек замер: шаг " + std::to_wstring(g_ui.burstStep) + L" / 10...")
        : u8w(g_ui.state.status_line);
    SendMessageW(g_ui.hStatus, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(txt.c_str()));
}

void refresh_files_list() {
    if (!g_ui.hListFiles) return;
    SendMessageW(g_ui.hListFiles, LB_RESETCONTENT, 0, 0);
    for (const auto& f : g_ui.state.archive_files) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << "[" << f.status << "] " << f.filename << "  (" << (f.size_bytes / 1024.0) << " КБ)";
        SendMessageW(g_ui.hListFiles, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u8w(oss.str()).c_str()));
    }
}

void refresh_all_views() {
    refresh_monitor_text();
    refresh_sensors_text();
    refresh_files_list();
    update_status_bar();
    if (g_ui.hCanvasThrusters) InvalidateRect(g_ui.hCanvasThrusters, nullptr, TRUE);
    if (g_ui.hCanvasPlot) InvalidateRect(g_ui.hCanvasPlot, nullptr, TRUE);
}

void show_tab(int idx) {
    g_ui.activeTab = idx;
    auto set_vis = [](const std::vector<HWND>& v, bool show) { for (HWND h : v) ShowWindow(h, show ? SW_SHOW : SW_HIDE); };
    set_vis(g_ui.tab0Ctrls, idx == 0); set_vis(g_ui.tab1Ctrls, idx == 1);
    set_vis(g_ui.tab2Ctrls, idx == 2); set_vis(g_ui.tab3Ctrls, idx == 3);
    set_vis(g_ui.tab4Ctrls, idx == 4); set_vis(g_ui.tab5Ctrls, idx == 5);
    refresh_all_views();
}

void refresh_monitor_text() {
    if (!g_ui.hEditMonitor) return;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "МОНИТОРИНГ АЗИПОДОВ (PORT / STBD) — " << azp::sea_condition_label(g_ui.state.sea) << "\r\n"
        << "========================================================================\r\n"
        << "PORT: обороты " << g_ui.state.port_aux.rpm << " об/мин | угол " << g_ui.state.port_aux.azimuth_deg
        << "° | масло " << g_ui.state.port_aux.oil_temp_c << " °C | Fe " << g_ui.state.port_aux.oil_iron_ppm
        << " ppm | H2O " << g_ui.state.port_aux.oil_water_ppm << " ppm\r\n"
        << "STBD: обороты " << g_ui.state.stbd_aux.rpm << " об/мин | угол " << g_ui.state.stbd_aux.azimuth_deg
        << "° | масло " << g_ui.state.stbd_aux.oil_temp_c << " °C | Fe " << g_ui.state.stbd_aux.oil_iron_ppm
        << " ppm | H2O " << g_ui.state.stbd_aux.oil_water_ppm << " ppm\r\n\r\n"
        << "Канал    | СКЗ мм/с | Зона | Эксцесс | Здоровье | RUL (ч) | Диагноз\r\n"
        << "---------+----------+------+---------+----------+---------+-------------------------------\r\n";
    for (const char* ck : svg::kSensorKeys) {
        std::string key(ck);
        auto dit = g_ui.state.diagnostics.find(key);
        if (dit == g_ui.state.diagnostics.end()) continue;
        const auto& d = dit->second;
        double hi = g_ui.state.predictions.count(key) ? g_ui.state.predictions.at(key).health_index : 100.0;
        std::string rul = (g_ui.state.predictions.count(key) && g_ui.state.predictions.at(key).rul_hours.has_value())
            ? std::to_string(static_cast<int>(std::round(*g_ui.state.predictions.at(key).rul_hours))) : "-";
        oss << std::left << std::setw(8) << key << " | " << std::right << std::setw(8) << d.rms_vel_mms
            << " |   " << d.iso_zone << "  | " << std::setw(7) << d.kurtosis_val << " | "
            << std::setw(7) << hi << "% | " << std::setw(7) << rul << " | " << d.dominant_fault << "\r\n";
    }
    if (g_ui.state.last_burst.valid) {
        const auto& b = g_ui.state.last_burst;
        oss << "\r\nПОСЛЕДНИЙ 10-СЕКУНДНЫЙ ЗАМЕР (10 отсчётов, ср / мин / макс):\r\n" << b.summary_note << "\r\n"
            << "  Обороты: ср=" << b.rpm.avg << " мин=" << b.rpm.min_val << " макс=" << b.rpm.max_val << " об/мин\r\n"
            << "  Угол ВРК: ср=" << b.azimuth_deg.avg << " мин=" << b.azimuth_deg.min_val << " макс=" << b.azimuth_deg.max_val << "°\r\n"
            << "  Масло T: ср=" << b.oil_temp_c.avg << " мин=" << b.oil_temp_c.min_val << " макс=" << b.oil_temp_c.max_val << " °C\r\n"
            << "  Железо Fe: ср=" << b.oil_iron_ppm.avg << " мин=" << b.oil_iron_ppm.min_val << " макс=" << b.oil_iron_ppm.max_val << " ppm\r\n"
            << "  Вода H2O: ср=" << b.oil_water_ppm.avg << " мин=" << b.oil_water_ppm.min_val << " макс=" << b.oil_water_ppm.max_val << " ppm\r\n";
    }
    oss << "\r\nАРХИВ СУДНА: сохранено=" << g_ui.state.total_saved_on_vessel
        << " | отправлено на берег=" << g_ui.state.total_sent_to_shore
        << " | файлов=" << g_ui.state.archive_files.size() << "\r\n";
    SetWindowTextW(g_ui.hEditMonitor, u8w(oss.str()).c_str());
}

void refresh_sensors_text() {
    if (!g_ui.hEditSensors) return;
    const std::string& key = g_ui.state.active_sensor;
    const auto& aux = g_ui.state.aux_for_sensor(key);
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "АКТИВНЫЙ ДАТЧИК: " << key << " — " << g_ui.state.cfg.get_sensor_name(key) << "\r\n"
        << "========================================================================\r\n";
    switch (g_ui.selectedParam) {
        case 0: oss << "  [ДАТЧИК ОБОРОТОВ] Текущее значение: " << aux.rpm << " об/мин\r\n"; break;
        case 1: oss << "  [ДАТЧИК УГЛА ВРК] Текущий угол: " << aux.azimuth_deg << " град\r\n"; break;
        case 2: oss << "  [ТЕМПЕРАТУРА МАСЛА] " << aux.oil_temp_c << " °C (порог >70 °C)\r\n"; break;
        case 3: oss << "  [ЖЕЛЕЗО Fe] " << aux.oil_iron_ppm << " ppm (порог >60 ppm)\r\n"; break;
        case 4: oss << "  [ВОДА H2O] " << aux.oil_water_ppm << " ppm (порог >400 ppm)\r\n"; break;
        default: oss << "  [ДАТЧИК ВИБРАЦИИ] Активен для БПФ / огибающей и 10-сек замера.\r\n"; break;
    }
    auto dit = g_ui.state.diagnostics.find(key);
    if (dit != g_ui.state.diagnostics.end()) {
        const auto& d = dit->second;
        oss << "\r\nВибродиагностика (" << d.iso_standard_ref << "):\r\n"
            << "  СКЗ=" << d.rms_vel_mms << " мм/с (Зона " << d.iso_zone << ", пороги "
            << d.iso_zone_thresholds.a_max << " / " << d.iso_zone_thresholds.b_max << " / " << d.iso_zone_thresholds.c_max << ")\r\n"
            << "  Ускорение=" << d.rms_acc_ms2 << " м/с² | Эксцесс=" << d.kurtosis_val << " | Пик-фактор=" << d.crest_factor << "\r\n"
            << "  1X=" << d.amp_1x << " | 2X=" << d.amp_2x << " | BFF=" << d.amp_bff << " | BPFO=" << d.env_bpfo << " | BPFI=" << d.env_bpfi << "\r\n"
            << "  Диагноз: " << d.dominant_fault << "\r\n";
        for (const auto& r : d.recommendations) oss << "    - " << r << "\r\n";
    }
    if (g_ui.state.last_burst.valid && g_ui.state.last_burst.sensor_key == key) {
        oss << "\r\nТаблица 10-сек замера (10 отсчётов):\r\n  #  |  t,c | СКЗ, мм/с | Уск., м/с2 | Эксц. | Обор. | Угол | T°C  | Fe  | H2O\r\n";
        for (const auto& s : g_ui.state.last_burst.samples) {
            oss << "  " << std::setw(2) << s.index << " | " << std::setw(4) << s.elapsed_sec
                << " | " << std::setw(9) << s.rms_vel_mms << " | " << std::setw(10) << s.rms_acc_ms2
                << " | " << std::setw(5) << s.kurtosis << " | " << std::setw(5) << std::setprecision(1) << s.aux.rpm
                << " | " << std::setw(4) << s.aux.azimuth_deg << " | " << std::setw(4) << s.aux.oil_temp_c
                << " | " << std::setw(3) << std::setprecision(0) << s.aux.oil_iron_ppm
                << " | " << std::setw(4) << s.aux.oil_water_ppm << std::setprecision(2) << "\r\n";
        }
    }
    SetWindowTextW(g_ui.hEditSensors, u8w(oss.str()).c_str());
}
} // namespace azp_ui
