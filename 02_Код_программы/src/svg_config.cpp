#include "svg_config.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace svg {

namespace {

double round2(double v) {
    return std::round(v * 100.0) / 100.0;
}

const std::map<std::string, std::vector<std::string>>& classic_fault_modes() {
    static const std::map<std::string, std::vector<std::string>> m = {
        {"sensor_1", {"normal", "imbalance", "misalignment", "bearing", "looseness", "cylinder_misfire"}},
        {"sensor_2", {"normal", "imbalance", "misalignment", "bearing", "looseness", "cylinder_misfire"}},
        {"sensor_3", {"normal", "imbalance", "misalignment", "bearing", "looseness"}},
        {"sensor_4", {"normal", "imbalance", "bearing", "cavitation", "looseness"}},
        {"sensor_5", {"normal", "imbalance", "misalignment", "bearing", "looseness", "cylinder_misfire"}},
        {"sensor_6", {"normal", "gear_wear", "gear_tooth_crack", "bearing", "misalignment", "looseness"}},
        {"sensor_7", {"normal", "cavitation", "imbalance", "bearing", "gear_wear", "looseness"}},
        {"sensor_8", {"normal", "hydraulic_pulsation", "cavitation", "bearing", "imbalance", "misalignment", "looseness"}},
        {"sensor_9", {"normal", "hydraulic_pulsation", "looseness", "bearing", "cavitation", "imbalance", "misalignment"}},
    };
    return m;
}

const std::map<std::string, std::vector<std::string>>& azipod_fault_modes() {
    static const std::map<std::string, std::vector<std::string>> m = {
        {"sensor_1", {"normal", "bearing", "imbalance", "misalignment", "looseness", "electromagnetic_2f"}},
        {"sensor_2", {"normal", "bearing", "cavitation", "imbalance", "misalignment", "looseness"}},
        {"sensor_3", {"normal", "misalignment", "bearing", "cavitation", "looseness", "imbalance"}},
        {"sensor_4", {"normal", "cavitation", "bearing", "imbalance", "looseness"}},
        {"sensor_5", {"normal", "bearing", "imbalance", "misalignment", "looseness", "electromagnetic_2f"}},
        {"sensor_6", {"normal", "bearing", "cavitation", "imbalance", "misalignment", "looseness"}},
        {"sensor_7", {"normal", "misalignment", "bearing", "cavitation", "looseness", "imbalance"}},
        {"sensor_8", {"normal", "cavitation", "bearing", "imbalance", "looseness"}},
        {"sensor_9", {"normal", "imbalance", "misalignment", "bearing", "looseness", "cylinder_misfire"}},
    };
    return m;
}

} // namespace

const std::map<std::string, SystemProfile>& classic_system_profiles() {
    static const std::map<std::string, SystemProfile> profiles = {
        {"sensor_1", {"sensor_1", "main_engine", 750.0, true, {8.98, 11.02, 3.42, 0.449}, 1.8, 4.5, 11.2, "ISO 20816-6 / РМРС (ГД)", "FIRING", "bearing"}},
        {"sensor_2", {"sensor_2", "main_engine", 750.0, true, {8.98, 11.02, 3.42, 0.449}, 1.8, 4.5, 11.2, "ISO 20816-6 / РМРС (ГД)", "FIRING", "misalignment"}},
        {"sensor_3", {"sensor_3", "shaft_line", 750.0, true, {14.62, 17.41, 5.71, 0.457}, 1.8, 4.5, 11.2, "ISO 20816-3 / РМРС (Валопровод)", "BFF", "bearing"}},
        {"sensor_4", {"sensor_4", "propeller", 750.0, true, {10.40, 13.60, 4.20, 0.435}, 1.8, 4.5, 11.2, "ISO 20816-3 / РМРС (Дейдвуд)", "BFF", "cavitation"}},
        {"sensor_5", {"sensor_5", "diesel_gen", 1500.0, false, {7.64, 10.36, 2.95, 0.424}, 2.3, 4.5, 11.2, "ГОСТ ИСО 10816-6 / РМРС (ДГ на аморт.)", "FIRING", "cylinder_misfire"}},
        {"sensor_6", {"sensor_6", "gearbox", 750.0, true, {11.20, 13.80, 4.45, 0.448}, 1.8, 4.5, 11.2, "ISO 20816-3 / РМРС (Главный редуктор)", "GMF", "gear_wear"}},
        {"sensor_7", {"sensor_7", "thruster", 900.0, false, {9.85, 12.15, 3.85, 0.446}, 1.8, 4.5, 11.2, "ISO 20816-3 / РМРС (Подрул. устр.)", "BFF", "cavitation"}},
        {"sensor_8", {"sensor_8", "pumps_compressors", 1480.0, false, {6.82, 9.18, 2.68, 0.415}, 1.4, 2.8, 7.1, "ГОСТ ИСО 10816-3 / ISO 20816-7 (Насосы)", "VPF", "hydraulic_pulsation"}},
        {"sensor_9", {"sensor_9", "steering_gear", 1450.0, false, {6.45, 8.55, 2.52, 0.410}, 1.4, 3.5, 7.1, "ISO 20816-3 / РМРС (Рулевая машина)", "PPF", "hydraulic_pulsation"}},
    };
    return profiles;
}

const std::map<std::string, SystemProfile>& azipod_system_profiles() {
    static const BearingFactors kNde{14.62, 17.41, 5.71, 0.457};
    static const BearingFactors kDe{10.40, 13.60, 4.20, 0.435};
    static const std::map<std::string, SystemProfile> profiles = {
        {"sensor_1", {"sensor_1", "azipod_port_nde", 190.0, true, kNde, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck PORT", "BFF", "bearing"}},
        {"sensor_2", {"sensor_2", "azipod_port_de", 190.0, true, kDe, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck PORT", "BFF", "bearing"}},
        {"sensor_3", {"sensor_3", "azipod_port_axial", 190.0, true, kNde, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck PORT", "BFF", "misalignment"}},
        {"sensor_4", {"sensor_4", "azipod_port_de", 190.0, true, kDe, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck PORT", "BFF", "cavitation"}},
        {"sensor_5", {"sensor_5", "azipod_stbd_nde", 190.0, false, kNde, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck STBD", "BFF", "bearing"}},
        {"sensor_6", {"sensor_6", "azipod_stbd_de", 190.0, false, kDe, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck STBD", "BFF", "bearing"}},
        {"sensor_7", {"sensor_7", "azipod_stbd_axial", 190.0, false, kNde, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck STBD", "BFF", "misalignment"}},
        {"sensor_8", {"sensor_8", "azipod_stbd_de", 190.0, false, kDe, 1.8, 4.95, 7.1, "DIN ISO 10816-3 / FAG ProCheck STBD", "BFF", "cavitation"}},
        {"sensor_9", {"sensor_9", "diesel_gen", 750.0, false, {7.64, 10.36, 2.95, 0.424}, 2.3, 4.5, 11.2, "ГОСТ ИСО 10816-6 / РМРС (ГЭС ВРК)", "FIRING", "cylinder_misfire"}},
    };
    return profiles;
}

const std::map<std::string, std::string>& default_sensor_names(VesselMode mode) {
    static const std::map<std::string, std::string> classic = {
        {"sensor_1", "ГД — Носовая опора"},
        {"sensor_2", "ГД — Кормовая опора / Маховик"},
        {"sensor_3", "Валопровод — Упорный подшипник"},
        {"sensor_4", "Дейдвуд — Вал гребного винта"},
        {"sensor_5", "Дизель-генераторы (ДГ) — Опора генератора"},
        {"sensor_6", "Главный редуктор — Зубчатая передача"},
        {"sensor_7", "Подруливающее устройство — Приводной узел"},
        {"sensor_8", "Судовые насосы/компрессоры — Насосный агрегат"},
        {"sensor_9", "Рулевая машина — Гидропривод / Баллер"},
    };
    static const std::map<std::string, std::string> azipod = {
        {"sensor_1", "Azipod PORT 70-Q1 — Подшипник NDE (радиальный, верт.)"},
        {"sensor_2", "Azipod PORT 70-Q2 — Подшипник DE винта (радиальный, верт.)"},
        {"sensor_3", "Azipod PORT 70-Q3 — Корпус подшипника NDE (осевой)"},
        {"sensor_4", "Azipod PORT 70-Q4 — Подшипник DE винта №2 (радиальный, верт.)"},
        {"sensor_5", "Azipod STBD 70-Q1 — Подшипник NDE (радиальный, верт.)"},
        {"sensor_6", "Azipod STBD 70-Q2 — Подшипник DE винта (радиальный, верт.)"},
        {"sensor_7", "Azipod STBD 70-Q3 — Корпус подшипника NDE (осевой)"},
        {"sensor_8", "Azipod STBD 70-Q4 — Подшипник DE винта №2 (радиальный, верт.)"},
        {"sensor_9", "ГЭС / Главный дизель-генератор — Питание ВРК"},
    };
    return (mode == VesselMode::AzipodTwin) ? azipod : classic;
}

const std::map<std::string, std::string>& default_sensor_short(VesselMode mode) {
    static const std::map<std::string, std::string> classic = {
        {"sensor_1", "Д1: ГД Нос"},
        {"sensor_2", "Д2: ГД Корма"},
        {"sensor_3", "Д3: Валопровод"},
        {"sensor_4", "Д4: Дейдвуд/Винт"},
        {"sensor_5", "Д5: Дизель-ген."},
        {"sensor_6", "Д6: Гл. редуктор"},
        {"sensor_7", "Д7: Подрул. устр."},
        {"sensor_8", "Д8: Насосы/Компр."},
        {"sensor_9", "Д9: Рулевая маш."},
    };
    static const std::map<std::string, std::string> azipod = {
        {"sensor_1", "Д1: PORT 70-Q1 (NDE)"},
        {"sensor_2", "Д2: PORT 70-Q2 (DE)"},
        {"sensor_3", "Д3: PORT 70-Q3 (Осев.)"},
        {"sensor_4", "Д4: PORT 70-Q4 (DE2)"},
        {"sensor_5", "Д5: STBD 70-Q1 (NDE)"},
        {"sensor_6", "Д6: STBD 70-Q2 (DE)"},
        {"sensor_7", "Д7: STBD 70-Q3 (Осев.)"},
        {"sensor_8", "Д8: STBD 70-Q4 (DE2)"},
        {"sensor_9", "Д9: ГЭС / ДГ ВРК"},
    };
    return (mode == VesselMode::AzipodTwin) ? azipod : classic;
}

const std::map<std::string, std::string>& schematic_card_short(VesselMode mode) {
    static const std::map<std::string, std::string> classic = {
        {"sensor_1", "Д1 ГД Нос"},
        {"sensor_2", "Д2 ГД Корма"},
        {"sensor_3", "Д3 Валопров."},
        {"sensor_4", "Д4 Дейдвуд"},
        {"sensor_5", "Д5 Диз.-ген."},
        {"sensor_6", "Д6 Редуктор"},
        {"sensor_7", "Д7 Подрул."},
        {"sensor_8", "Д8 Насосы"},
        {"sensor_9", "Д9 Рул. маш."},
    };
    static const std::map<std::string, std::string> azipod = {
        {"sensor_1", "Д1 PORT NDE"},
        {"sensor_2", "Д2 PORT DE1"},
        {"sensor_3", "Д3 PORT Ось"},
        {"sensor_4", "Д4 PORT DE2"},
        {"sensor_5", "Д5 STBD NDE"},
        {"sensor_6", "Д6 STBD DE1"},
        {"sensor_7", "Д7 STBD Ось"},
        {"sensor_8", "Д8 STBD DE2"},
        {"sensor_9", "Д9 ГЭС/ДГ"},
    };
    return (mode == VesselMode::AzipodTwin) ? azipod : classic;
}

const std::map<std::string, std::string>& channel_tile_labels(VesselMode mode) {
    static const std::map<std::string, std::string> classic = {
        {"sensor_1", "Д1\nГД НОС"},
        {"sensor_2", "Д2\nГД КОРМА"},
        {"sensor_3", "Д3\nВАЛОПР."},
        {"sensor_4", "Д4\nДЕЙДВУД"},
        {"sensor_5", "Д5\nДИЗ.-ГЕН."},
        {"sensor_6", "Д6\nРЕДУКТ."},
        {"sensor_7", "Д7\nПОДРУЛ."},
        {"sensor_8", "Д8\nНАСОСЫ"},
        {"sensor_9", "Д9\nРУЛЕВАЯ"},
    };
    static const std::map<std::string, std::string> azipod = {
        {"sensor_1", "Д1 PORT\n70-Q1 NDE"},
        {"sensor_2", "Д2 PORT\n70-Q2 DE"},
        {"sensor_3", "Д3 PORT\n70-Q3 Ось"},
        {"sensor_4", "Д4 PORT\n70-Q4 DE2"},
        {"sensor_5", "Д5 STBD\n70-Q1 NDE"},
        {"sensor_6", "Д6 STBD\n70-Q2 DE"},
        {"sensor_7", "Д7 STBD\n70-Q3 Ось"},
        {"sensor_8", "Д8 STBD\n70-Q4 DE2"},
        {"sensor_9", "Д9 ГЭС\nДИЗ.-ГЕН."},
    };
    return (mode == VesselMode::AzipodTwin) ? azipod : classic;
}

const std::map<std::string, std::string>& fault_mode_names() {
    static const std::map<std::string, std::string> names = {
        {"normal", "Норма (исправная работа)"},
        {"imbalance", "Дисбаланс вала / ротора / винта (1X)"},
        {"misalignment", "Расцентровка / перекос валов (2X)"},
        {"bearing", "Дефект подшипника (ударная огибающая)"},
        {"cavitation", "Кавитация / аэрация (ВЧ-шум)"},
        {"looseness", "Ослабление фундамента / люфт опоры"},
        {"cylinder_misfire", "Несимметрия циклов / пропуск вспышки (0.5X + FIRING)"},
        {"gear_wear", "Износ / питтинг зубьев передачи (GMF)"},
        {"gear_tooth_crack", "Скол / трещина зуба шестерни (ударная модуляция GMF)"},
        {"hydraulic_pulsation", "Пульсация лопаток / плунжеров (VPF / PPF)"},
        {"electromagnetic_2f", "Электромагнитная вибрация статора (2f = 100 Гц)"},
    };
    return names;
}

const std::vector<std::string>& fault_mode_keys() {
    static const std::vector<std::string> keys = {
        "normal",
        "imbalance",
        "misalignment",
        "bearing",
        "cavitation",
        "looseness",
        "cylinder_misfire",
        "gear_wear",
        "gear_tooth_crack",
        "hydraulic_pulsation",
        "electromagnetic_2f",
    };
    return keys;
}

std::string fault_mode_display_name(const std::string& mode_code) {
    const auto& names = fault_mode_names();
    auto it = names.find(mode_code);
    return (it != names.end()) ? it->second : mode_code;
}

HardwareConfig::HardwareConfig()
    : sensor_names(default_sensor_names(VesselMode::ClassicSeu)) {}

const std::map<std::string, std::string>& HardwareConfig::get_default_sensor_names() const {
    return default_sensor_names(vessel_mode);
}

const std::map<std::string, std::string>& HardwareConfig::get_sensor_short() const {
    return default_sensor_short(vessel_mode);
}

const std::map<std::string, std::string>& HardwareConfig::get_schematic_card_short() const {
    return schematic_card_short(vessel_mode);
}

const std::map<std::string, std::string>& HardwareConfig::get_channel_tile_labels() const {
    return channel_tile_labels(vessel_mode);
}

std::array<const char*, kNumSensors> HardwareConfig::get_schematic_display_order() const {
    return is_azipod_mode() ? kAzipodDisplayOrder : kClassicDisplayOrder;
}

const SystemProfile& HardwareConfig::get_profile(const std::string& sensor_key) const {
    const auto& profiles = is_azipod_mode() ? azipod_system_profiles() : classic_system_profiles();
    auto it = profiles.find(sensor_key);
    if (it != profiles.end()) {
        return it->second;
    }
    return profiles.at("sensor_1");
}

std::vector<std::string> HardwareConfig::get_allowed_fault_modes(const std::string& sensor_key) const {
    const auto& table = is_azipod_mode() ? azipod_fault_modes() : classic_fault_modes();
    auto it = table.find(sensor_key);
    if (it != table.end()) {
        return it->second;
    }
    return fault_mode_keys();
}

BearingFactors HardwareConfig::get_bearing_factors(const std::string& sensor_key) const {
    const auto& profiles = is_azipod_mode() ? azipod_system_profiles() : classic_system_profiles();
    auto it = profiles.find(sensor_key);
    if (it != profiles.end()) {
        return it->second.bearing_factors;
    }
    return BearingFactors{8.98, 11.02, 3.42, 0.449};
}

IsoThresholds HardwareConfig::get_iso_thresholds(const std::string& sensor_key) const {
    if (!use_system_iso_zones) {
        double a = zone_a_max_mms;
        double b = std::max(zone_b_max_mms, round2(a + 0.1));
        double c = std::max(zone_c_max_mms, round2(b + 0.1));
        return {a, b, c};
    }

    const auto& profiles = is_azipod_mode() ? azipod_system_profiles() : classic_system_profiles();
    auto it = profiles.find(sensor_key);
    double base_a = (it != profiles.end()) ? it->second.iso_a_max : 1.8;
    double base_b = (it != profiles.end()) ? it->second.iso_b_max : (is_azipod_mode() ? 4.95 : 4.5);
    double base_c = (it != profiles.end()) ? it->second.iso_c_max : (is_azipod_mode() ? 7.1 : 11.2);

    double ref_b = is_azipod_mode() ? 4.95 : 4.5;
    double ref_c = is_azipod_mode() ? 7.1 : 11.2;

    double sa = zone_a_max_mms / 1.8;
    double sb = zone_b_max_mms / ref_b;
    double sc = zone_c_max_mms / ref_c;

    double a = round2(base_a * sa);
    double b = std::max(round2(base_b * sb), round2(a + 0.1));
    double c = std::max(round2(base_c * sc), round2(b + 0.1));
    return {a, b, c};
}

double HardwareConfig::get_channel_rpm(const std::string& sensor_key, double main_rpm) const {
    if (is_azipod_mode()) {
        if (sensor_key == "sensor_1" || sensor_key == "sensor_2" ||
            sensor_key == "sensor_3" || sensor_key == "sensor_4") {
            return main_rpm;
        }
        if (sensor_key == "sensor_5" || sensor_key == "sensor_6" ||
            sensor_key == "sensor_7" || sensor_key == "sensor_8") {
            return azipod_stbd_rpm;
        }
        if (sensor_key == "sensor_9") {
            return dg_rpm;
        }
        return main_rpm;
    }

    if (sensor_key == "sensor_5") return dg_rpm;
    if (sensor_key == "sensor_7") return thruster_rpm;
    if (sensor_key == "sensor_8") return pump_rpm;
    if (sensor_key == "sensor_9") return steering_rpm;
    return main_rpm;
}

std::string HardwareConfig::get_sensor_name(const std::string& sensor_key) const {
    auto it = sensor_names.find(sensor_key);
    if (it != sensor_names.end() && !it->second.empty()) {
        return it->second;
    }
    const auto& defaults = get_default_sensor_names();
    auto dit = defaults.find(sensor_key);
    return (dit != defaults.end()) ? dit->second : sensor_key;
}

bool HardwareConfig::save_json(const std::filesystem::path& path) const {
    try {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        nlohmann::json j;
        j["sample_rate_hz"] = sample_rate_hz;
        j["adc_vref"] = adc_vref;
        j["adc_gain"] = adc_gain;
        j["sensor_sensitivity_mv_per_g"] = sensor_sensitivity_mv_per_g;
        j["zero_offset_v"] = zero_offset_v;
        j["propeller_blades"] = propeller_blades;
        j["engine_cylinders"] = engine_cylinders;
        j["engine_strokes"] = engine_strokes;
        j["zone_a_max_mms"] = zone_a_max_mms;
        j["zone_b_max_mms"] = zone_b_max_mms;
        j["zone_c_max_mms"] = zone_c_max_mms;
        j["dg_rpm"] = dg_rpm;
        j["dg_cylinders"] = dg_cylinders;
        j["dg_strokes"] = dg_strokes;
        j["gearbox_ratio"] = gearbox_ratio;
        j["gearbox_pinion_teeth"] = gearbox_pinion_teeth;
        j["thruster_rpm"] = thruster_rpm;
        j["thruster_blades"] = thruster_blades;
        j["thruster_bevel_teeth"] = thruster_bevel_teeth;
        j["pump_rpm"] = pump_rpm;
        j["pump_vanes"] = pump_vanes;
        j["steering_rpm"] = steering_rpm;
        j["steering_pistons"] = steering_pistons;
        j["vessel_mode"] = vessel_mode_to_string(vessel_mode);
        j["azipod_stbd_rpm"] = azipod_stbd_rpm;
        j["use_system_iso_zones"] = use_system_iso_zones;
        j["sensor_names"] = sensor_names;

        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs << j.dump(2, ' ', false);
        return ofs.good();
    } catch (...) {
        return false;
    }
}

HardwareConfig HardwareConfig::load_json(const std::filesystem::path& path) {
    HardwareConfig cfg;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return cfg;
    }
    try {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs.is_open()) {
            return cfg;
        }
        nlohmann::json data = nlohmann::json::parse(ifs);
        if (!data.is_object()) {
            return cfg;
        }

        auto get_double = [&](const char* key, double& dst) {
            if (data.contains(key) && data[key].is_number()) dst = data[key].get<double>();
        };
        auto get_int = [&](const char* key, int& dst) {
            if (data.contains(key) && data[key].is_number_integer()) dst = data[key].get<int>();
            else if (data.contains(key) && data[key].is_number()) dst = static_cast<int>(data[key].get<double>());
        };
        auto get_bool = [&](const char* key, bool& dst) {
            if (data.contains(key) && data[key].is_boolean()) dst = data[key].get<bool>();
        };

        get_double("sample_rate_hz", cfg.sample_rate_hz);
        get_double("adc_vref", cfg.adc_vref);
        get_int("adc_gain", cfg.adc_gain);
        get_double("sensor_sensitivity_mv_per_g", cfg.sensor_sensitivity_mv_per_g);
        get_double("zero_offset_v", cfg.zero_offset_v);
        get_int("propeller_blades", cfg.propeller_blades);
        get_int("engine_cylinders", cfg.engine_cylinders);
        get_int("engine_strokes", cfg.engine_strokes);
        get_double("zone_a_max_mms", cfg.zone_a_max_mms);
        get_double("zone_b_max_mms", cfg.zone_b_max_mms);
        get_double("zone_c_max_mms", cfg.zone_c_max_mms);
        get_double("dg_rpm", cfg.dg_rpm);
        get_int("dg_cylinders", cfg.dg_cylinders);
        get_int("dg_strokes", cfg.dg_strokes);
        get_double("gearbox_ratio", cfg.gearbox_ratio);
        get_int("gearbox_pinion_teeth", cfg.gearbox_pinion_teeth);
        get_double("thruster_rpm", cfg.thruster_rpm);
        get_int("thruster_blades", cfg.thruster_blades);
        get_int("thruster_bevel_teeth", cfg.thruster_bevel_teeth);
        get_double("pump_rpm", cfg.pump_rpm);
        get_int("pump_vanes", cfg.pump_vanes);
        get_double("steering_rpm", cfg.steering_rpm);
        get_int("steering_pistons", cfg.steering_pistons);
        if (data.contains("vessel_mode") && data["vessel_mode"].is_string()) {
            cfg.vessel_mode = vessel_mode_from_string(data["vessel_mode"].get<std::string>());
        }
        get_double("azipod_stbd_rpm", cfg.azipod_stbd_rpm);
        get_bool("use_system_iso_zones", cfg.use_system_iso_zones);

        cfg.sensor_names = default_sensor_names(cfg.vessel_mode);
        if (data.contains("sensor_names") && data["sensor_names"].is_object()) {
            for (const auto& [sk, sv] : data["sensor_names"].items()) {
                if (sv.is_string()) {
                    cfg.sensor_names[sk] = sv.get<std::string>();
                }
            }
        }
        return cfg;
    } catch (...) {
        return HardwareConfig{};
    }
}

} // namespace svg
