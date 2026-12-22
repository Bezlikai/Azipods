#include "azipod_model.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace azp {

namespace {
double r2(double v) { return std::round(v * 100.0) / 100.0; }
std::string escape_html(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c; break;
        }
    }
    return out;
}
} // namespace

std::filesystem::path AppState::save_current_to_vessel(std::string* out_err) {
    ensure_dirs();
    std::string stamp = now_timestamp_compact();
    std::string stem = "azipod_" + stamp + "_" + sea_condition_key(sea);
    auto svgb_path = vessel_dir / (stem + ".svgb");
    auto csv_path = vessel_dir / (stem + ".csv");
    auto json_path = vessel_dir / (stem + ".json");

    if (!svg::save_svgb_measurement(svgb_path, current_frame, stem, "AzipodGuard " + now_timestamp_human())) {
        if (out_err) *out_err = "Не удалось сохранить .svgb в архив судна.";
        return {};
    }
    svg::save_csv_measurement(csv_path, current_frame);

    nlohmann::json j;
    j["saved_at"] = now_timestamp_human();
    j["status"] = "saved_on_vessel";
    j["sea_condition"] = sea_condition_label(sea);
    j["active_sensor"] = active_sensor;
    j["port_aux"] = {{"rpm", r2(port_aux.rpm)}, {"azimuth_deg", r2(port_aux.azimuth_deg)}, {"oil_temp_c", r2(port_aux.oil_temp_c)}, {"oil_iron_ppm", r2(port_aux.oil_iron_ppm)}, {"oil_water_ppm", r2(port_aux.oil_water_ppm)}};
    j["stbd_aux"] = {{"rpm", r2(stbd_aux.rpm)}, {"azimuth_deg", r2(stbd_aux.azimuth_deg)}, {"oil_temp_c", r2(stbd_aux.oil_temp_c)}, {"oil_iron_ppm", r2(stbd_aux.oil_iron_ppm)}, {"oil_water_ppm", r2(stbd_aux.oil_water_ppm)}};
    if (last_burst.valid) {
        j["burst_10s"] = {
            {"sensor_key", last_burst.sensor_key}, {"samples", last_burst.samples.size()},
            {"vel_avg", r2(last_burst.vel_mms.avg)}, {"vel_min", r2(last_burst.vel_mms.min_val)}, {"vel_max", r2(last_burst.vel_mms.max_val)},
            {"acc_avg", r2(last_burst.acc_ms2.avg)}, {"oil_temp_avg", r2(last_burst.oil_temp_c.avg)},
            {"oil_iron_avg", r2(last_burst.oil_iron_ppm.avg)}, {"oil_water_avg", r2(last_burst.oil_water_ppm.avg)},
            {"iso_zone", last_burst.iso_zone}
        };
    }
    nlohmann::json ch_arr = nlohmann::json::array();
    for (const char* ck : svg::kSensorKeys) {
        std::string key(ck);
        auto dit = diagnostics.find(key);
        if (dit == diagnostics.end()) continue;
        const auto& d = dit->second;
        nlohmann::json item;
        item["sensor_key"] = key; item["sensor_name"] = d.sensor_name;
        item["rms_vel_mms"] = r2(d.rms_vel_mms); item["rms_acc_ms2"] = r2(d.rms_acc_ms2);
        item["kurtosis"] = r2(d.kurtosis_val); item["crest_factor"] = r2(d.crest_factor);
        item["iso_zone"] = d.iso_zone; item["fault"] = d.dominant_fault;
        if (predictions.count(key) > 0) {
            const auto& pr = predictions.at(key);
            item["health_index"] = r2(pr.health_index);
            item["anomaly_score"] = r2(pr.anomaly_score);
            if (pr.rul_hours.has_value()) item["rul_hours"] = r2(*pr.rul_hours);
        }
        ch_arr.push_back(item);
    }
    j["channels"] = ch_arr;
    std::ofstream ofs(json_path, std::ios::binary | std::ios::trunc);
    ofs << j.dump(2, ' ', false);
    ofs.close();

    auto txt_path = vessel_dir / (stem + ".txt");
    {
        std::ofstream tfs(txt_path, std::ios::binary | std::ios::trunc);
        tfs << "\xEF\xBB\xBF";
        tfs << "AZIPODGUARD — ОТЧЁТ ЗАМЕРА (ОТКРЫВАЕТСЯ В БЛОКНОТЕ)\r\n";
        tfs << "========================================================\r\n";
        tfs << "Дата и время : " << now_timestamp_human() << "\r\n";
        tfs << "Условия воды : " << sea_condition_label(sea) << "\r\n";
        tfs << "Активный дат.: " << active_sensor << "\r\n\r\n";
        tfs << std::fixed << std::setprecision(2);
        tfs << "[PORT — Левый борт]\r\n";
        tfs << "  Обороты     : " << port_aux.rpm << " об/мин\r\n";
        tfs << "  Угол ВРК    : " << port_aux.azimuth_deg << " град\r\n";
        tfs << "  Темп. масла : " << port_aux.oil_temp_c << " °C\r\n";
        tfs << "  Железо Fe   : " << port_aux.oil_iron_ppm << " ppm\r\n";
        tfs << "  Вода H2O    : " << port_aux.oil_water_ppm << " ppm\r\n\r\n";
        tfs << "[STBD — Правый борт]\r\n";
        tfs << "  Обороты     : " << stbd_aux.rpm << " об/мин\r\n";
        tfs << "  Угол ВРК    : " << stbd_aux.azimuth_deg << " град\r\n";
        tfs << "  Темп. масла : " << stbd_aux.oil_temp_c << " °C\r\n";
        tfs << "  Железо Fe   : " << stbd_aux.oil_iron_ppm << " ppm\r\n";
        tfs << "  Вода H2O    : " << stbd_aux.oil_water_ppm << " ppm\r\n\r\n";
        if (last_burst.valid) {
            tfs << "[10-СЕКУНДНЫЙ ЗАМЕР]\r\n";
            tfs << "  " << last_burst.summary_note << "\r\n\r\n";
        }
        tfs << "[КАНАЛЫ ВИБРОДИАГНОСТИКИ]\r\n";
        for (const char* ck : svg::kSensorKeys) {
            std::string key(ck);
            auto dit = diagnostics.find(key);
            if (dit == diagnostics.end()) continue;
            const auto& d = dit->second;
            double hi = predictions.count(key) ? predictions.at(key).health_index : 100.0;
            tfs << "  " << key << " | СКЗ=" << d.rms_vel_mms << " мм/с | Зона " << d.iso_zone
                << " | Эксцесс=" << d.kurtosis_val << " | Здоровье=" << hi << "% | " << d.dominant_fault << "\r\n";
        }
        tfs << "\r\nФайлы этого замера:\r\n";
        tfs << "  - " << txt_path.filename().string() << " (текст для Блокнота)\r\n";
        tfs << "  - " << stem << ".doc (отчёт для Word)\r\n";
        tfs << "  - " << csv_path.filename().string() << " (таблица для Excel)\r\n";
        tfs << "  - " << json_path.filename().string() << " (структурированный JSON)\r\n";
        tfs << "  - " << svgb_path.filename().string() << " (полный архив сигналов)\r\n";
    }

    // Also write Word-compatible RTF report (.doc) for clean opening in MS Word / LibreOffice
    auto doc_path = vessel_dir / (stem + ".doc");
    {
        std::ofstream dfs(doc_path, std::ios::binary | std::ios::trunc);
        dfs << "{\\rtf1\\ansi\\ansicpg65001\\deff0{\\fonttbl{\\f0\\fnil\\fcharset204 Calibri;}}"
            << "\\viewkind4\\uc1\\pard\\cf0\\f0\\fs24"
            << "\\b OTCHET AZIPODGUARD — DIAGNOSTIKA VRK (PORT / STBD)\\b0\\par\\par"
            << "Data i vremya: " << now_timestamp_human() << "\\par"
            << "Usloviya plavaniya: " << sea_condition_key(sea) << "\\par"
            << "Aktivnyi datchik: " << active_sensor << "\\par\\par"
            << std::fixed << std::setprecision(2)
            << "\\b [PORT — Levyi bort]\\b0\\par"
            << "Oboroty: " << port_aux.rpm << " RPM | Ugol VRK: " << port_aux.azimuth_deg
            << " deg | Maslo: " << port_aux.oil_temp_c << " C | Fe: " << port_aux.oil_iron_ppm
            << " ppm | H2O: " << port_aux.oil_water_ppm << " ppm\\par\\par"
            << "\\b [STBD — Pravyi bort]\\b0\\par"
            << "Oboroty: " << stbd_aux.rpm << " RPM | Ugol VRK: " << stbd_aux.azimuth_deg
            << " deg | Maslo: " << stbd_aux.oil_temp_c << " C | Fe: " << stbd_aux.oil_iron_ppm
            << " ppm | H2O: " << stbd_aux.oil_water_ppm << " ppm\\par\\par"
            << "\\b [VIBRODIAGNOSTIKA PO KANALAM]\\b0\\par";
        for (const char* ck : svg::kSensorKeys) {
            std::string key(ck);
            auto dit = diagnostics.find(key);
            if (dit == diagnostics.end()) continue;
            const auto& d = dit->second;
            double hi = predictions.count(key) ? predictions.at(key).health_index : 100.0;
            dfs << key << " | SKZ=" << d.rms_vel_mms << " mm/s | Zona " << d.iso_zone
                << " | Ekscess=" << d.kurtosis_val << " | Zdorovie=" << hi << "%\\par";
        }
        dfs << "}";
    }

    total_saved_on_vessel++;
    refresh_file_list();
    status_line = "Сохранено: " + txt_path.filename().string() + " (Блокнот) + " + doc_path.filename().string() + " (Word) + .csv / .json / .svgb";
    return txt_path;
}

std::filesystem::path AppState::export_vessel_to_shore(std::string* out_err) {
    ensure_dirs();
    auto pkg_dir = shore_dir / ("shore_package_" + now_timestamp_compact());
    std::error_code ec;
    std::filesystem::create_directories(pkg_dir, ec);
    bool has_json = false;
    if (std::filesystem::exists(vessel_dir, ec)) {
        for (const auto& e : std::filesystem::directory_iterator(vessel_dir, ec)) {
            if (e.is_regular_file() && e.path().extension() == ".json") { has_json = true; break; }
        }
    }
    if (!has_json) save_current_to_vessel(out_err);
    int copied = 0;
    nlohmann::json manifest;
    manifest["exported_at"] = now_timestamp_human();
    manifest["destination"] = "shore_center";
    manifest["sea_condition"] = sea_condition_label(sea);
    manifest["files"] = nlohmann::json::array();
    for (const auto& e : std::filesystem::directory_iterator(vessel_dir, ec)) {
        if (!e.is_regular_file()) continue;
        std::filesystem::copy_file(e.path(), pkg_dir / e.path().filename(), std::filesystem::copy_options::overwrite_existing, ec);
        if (!ec) { manifest["files"].push_back(e.path().filename().string()); copied++; }
    }
    {
        std::ofstream ofs(pkg_dir / "shore_summary.csv", std::ios::binary | std::ios::trunc);
        ofs << "\xEF\xBB\xBF" << "Канал;Узел;СКЗ_мм_с;Ускорение_м_с2;Эксцесс;Пик_фактор;Зона_ISO;Индекс_здоровья_%;RUL_ч;Диагноз\n";
        for (const char* ck : svg::kSensorKeys) {
            std::string key(ck);
            auto dit = diagnostics.find(key);
            if (dit == diagnostics.end()) continue;
            const auto& d = dit->second;
            double hi = predictions.count(key) ? predictions.at(key).health_index : 100.0;
            std::string rul = (predictions.count(key) && predictions.at(key).rul_hours.has_value())
                ? std::to_string(static_cast<int>(std::round(*predictions.at(key).rul_hours))) : "-";
            ofs << key << ";" << d.sensor_name << ";" << std::fixed << std::setprecision(2)
                << d.rms_vel_mms << ";" << d.rms_acc_ms2 << ";" << d.kurtosis_val << ";" << d.crest_factor
                << ";" << d.iso_zone << ";" << hi << ";" << rul << ";" << d.dominant_fault << "\n";
        }
    }
    {
        std::ofstream ofs(pkg_dir / "shore_report.html", std::ios::binary | std::ios::trunc);
        ofs << "<!DOCTYPE html><html lang='ru'><head><meta charset='utf-8'>"
            << "<title>AzipodGuard — Отчёт на берег</title>"
            << "<style>body{font-family:'Segoe UI',Arial,sans-serif;background:#fff;color:#000;margin:28px;}"
            << "table{border-collapse:collapse;width:100%;margin-top:16px;font-size:13px;}"
            << "th,td{border:1px solid #000;padding:6px 8px;text-align:left;}th{background:#f0f0f0;}</style></head><body>"
            << "<h1>Отчёт AzipodGuard для берегового центра</h1>"
            << "<p>Дата: " << escape_html(now_timestamp_human()) << " | Условия: " << escape_html(sea_condition_label(sea))
            << " | Файлов архива: " << copied << "</p><h2>Телеметрия ВРК</h2><p>"
            << std::fixed << std::setprecision(1)
            << "PORT: " << port_aux.rpm << " об/мин, угол " << port_aux.azimuth_deg << "°, масло " << port_aux.oil_temp_c
            << " °C, Fe " << port_aux.oil_iron_ppm << " ppm, H2O " << port_aux.oil_water_ppm << " ppm<br>"
            << "STBD: " << stbd_aux.rpm << " об/мин, угол " << stbd_aux.azimuth_deg << "°, масло " << stbd_aux.oil_temp_c
            << " °C, Fe " << stbd_aux.oil_iron_ppm << " ppm, H2O " << stbd_aux.oil_water_ppm << " ppm</p>";
        if (last_burst.valid) ofs << "<h2>Последний 10-сек замер</h2><p>" << escape_html(last_burst.summary_note) << "</p>";
        ofs << "<h2>Диагностика по каналам</h2><table><tr><th>Канал</th><th>Узел</th><th>СКЗ, мм/с</th>"
            << "<th>Зона</th><th>Здоровье, %</th><th>RUL, ч</th><th>Диагноз</th></tr>";
        for (const char* ck : svg::kSensorKeys) {
            std::string key(ck);
            auto dit = diagnostics.find(key);
            if (dit == diagnostics.end()) continue;
            const auto& d = dit->second;
            double hi = predictions.count(key) ? predictions.at(key).health_index : 100.0;
            std::string rul = (predictions.count(key) && predictions.at(key).rul_hours.has_value())
                ? std::to_string(static_cast<int>(std::round(*predictions.at(key).rul_hours))) : "—";
            ofs << "<tr><td>" << escape_html(key) << "</td><td>" << escape_html(d.sensor_name)
                << "</td><td>" << std::fixed << std::setprecision(2) << d.rms_vel_mms
                << "</td><td>" << escape_html(d.iso_zone) << "</td><td>" << std::setprecision(1) << hi
                << "</td><td>" << rul << "</td><td>" << escape_html(d.dominant_fault) << "</td></tr>";
        }
        ofs << "</table></body></html>";
    }
    // Export shore report also in Notepad-friendly .txt
    {
        std::ofstream tfs(pkg_dir / "shore_report.txt", std::ios::binary | std::ios::trunc);
        tfs << "\xEF\xBB\xBF";
        tfs << "AZIPODGUARD — СВОДКА ДЛЯ ОТПРАВКИ НА БЕРЕГ\r\n";
        tfs << "===========================================\r\n";
        tfs << "Дата      : " << now_timestamp_human() << "\r\n";
        tfs << "Вода      : " << sea_condition_label(sea) << "\r\n";
        tfs << "Файлов    : " << copied << "\r\n\r\n";
        tfs << std::fixed << std::setprecision(2);
        tfs << "PORT : " << port_aux.rpm << " об/мин | угол " << port_aux.azimuth_deg
            << "° | масло " << port_aux.oil_temp_c << " °C | Fe " << port_aux.oil_iron_ppm
            << " ppm | H2O " << port_aux.oil_water_ppm << " ppm\r\n";
        tfs << "STBD : " << stbd_aux.rpm << " об/мин | угол " << stbd_aux.azimuth_deg
            << "° | масло " << stbd_aux.oil_temp_c << " °C | Fe " << stbd_aux.oil_iron_ppm
            << " ppm | H2O " << stbd_aux.oil_water_ppm << " ppm\r\n\r\n";
        for (const char* ck : svg::kSensorKeys) {
            std::string key(ck);
            auto dit = diagnostics.find(key);
            if (dit == diagnostics.end()) continue;
            const auto& d = dit->second;
            double hi = predictions.count(key) ? predictions.at(key).health_index : 100.0;
            tfs << key << " | СКЗ=" << d.rms_vel_mms << " мм/с | Зона " << d.iso_zone
                << " | Здоровье=" << hi << "% | " << d.dominant_fault << "\r\n";
        }
    }
    std::ofstream mfs(pkg_dir / "manifest.json", std::ios::binary | std::ios::trunc);
    mfs << manifest.dump(2, ' ', false);
    total_sent_to_shore++;
    refresh_file_list();
    status_line = "Пакет для берега сформирован: " + pkg_dir.filename().string() + " (" + std::to_string(copied) + " файлов + отчёт HTML/CSV).";
    return pkg_dir;
}

void AppState::refresh_file_list() {
    archive_files.clear();
    std::error_code ec;
    auto scan_dir = [&](const std::filesystem::path& dir, const std::string& cat, const std::string& st) {
        if (!std::filesystem::exists(dir, ec)) return;
        for (const auto& e : std::filesystem::recursive_directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            archive_files.push_back({std::filesystem::relative(e.path(), base_dir, ec).generic_string(), e.path(), "", cat, st, e.file_size(ec)});
        }
    };
    scan_dir(vessel_dir, "vessel_archive", "На судне");
    scan_dir(shore_dir, "shore_export", "Отправлено на берег");
    scan_dir(config_dir, "config", "Конфиг");
    if (std::filesystem::exists(data_dir / "nb512_procheck.svgb", ec)) {
        auto p = data_dir / "nb512_procheck.svgb";
        archive_files.push_back({"data/nb512_procheck.svgb", p, "", "nb512", "Эталон NB512", std::filesystem::file_size(p, ec)});
    }
}

std::string AppState::build_analysis_report_text() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2)
        << "=== АНАЛИЗ И ПРОГНОЗ (RUL) — " << sea_condition_label(sea) << " ===\r\n"
        << "PORT: " << port_aux.rpm << " об/мин | угол " << port_aux.azimuth_deg << "° | масло " << port_aux.oil_temp_c << " °C | Fe " << port_aux.oil_iron_ppm << " ppm | H2O " << port_aux.oil_water_ppm << " ppm\r\n"
        << "STBD: " << stbd_aux.rpm << " об/мин | угол " << stbd_aux.azimuth_deg << "° | масло " << stbd_aux.oil_temp_c << " °C | Fe " << stbd_aux.oil_iron_ppm << " ppm | H2O " << stbd_aux.oil_water_ppm << " ppm\r\n\r\n";
    for (const char* ck : svg::kSensorKeys) {
        std::string key(ck);
        auto dit = diagnostics.find(key);
        if (dit == diagnostics.end()) continue;
        const auto& d = dit->second;
        oss << "[" << key << "] " << d.sensor_name << "\r\n"
            << "  СКЗ=" << d.rms_vel_mms << " мм/с | Зона " << d.iso_zone << " | Эксцесс=" << d.kurtosis_val << " | Пик-фактор=" << d.crest_factor << "\r\n";
        if (predictions.count(key) > 0) {
            const auto& pr = predictions.at(key);
            oss << "  Здоровье=" << pr.health_index << "% | Аномалия=" << pr.anomaly_score << " | Стадия: " << pr.degradation_stage << "\r\n";
            if (pr.rul_hours.has_value()) oss << "  Прогноз RUL (до Зоны D): ~" << *pr.rul_hours << " ч\r\n";
        }
        oss << "  Диагноз: " << d.dominant_fault << "\r\n";
    }
    auto check_oil = [&](const char* side, const AuxTelemetry& a) {
        if (a.oil_temp_c > 70.0 || a.oil_iron_ppm > 60.0 || a.oil_water_ppm > 400.0)
            oss << "  " << side << ": ПОВЫШЕННЫЙ ИЗНОС/НАГРЕВ — проверить фильтр, пробу масла и снизить нагрузку.\r\n";
        else if (a.oil_temp_c > 58.0 || a.oil_iron_ppm > 25.0 || a.oil_water_ppm > 180.0)
            oss << "  " << side << ": УМЕРЕННАЯ НАГРУЗКА — контролировать тренд Fe и H2O.\r\n";
        else oss << "  " << side << ": В НОРМЕ.\r\n";
    };
    oss << "\r\nОценка масла:\r\n";
    check_oil("PORT", port_aux);
    check_oil("STBD", stbd_aux);
    return oss.str();
}
} // namespace azp
