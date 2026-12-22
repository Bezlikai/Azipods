#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace svg {

inline constexpr const char* kAppTitle = "СЭУ-ВиброПрогноз — Вибродиагностика СЭУ и Азиподов (9 каналов)";
inline constexpr const char* kAppVersion = "2.1.0";

enum class VesselMode {
    ClassicSeu,
    AzipodTwin
};

inline std::string vessel_mode_to_string(VesselMode mode) {
    return (mode == VesselMode::AzipodTwin) ? "azipod_twin" : "classic_seu";
}

inline VesselMode vessel_mode_from_string(const std::string& s) {
    return (s == "azipod_twin") ? VesselMode::AzipodTwin : VesselMode::ClassicSeu;
}

inline std::string vessel_mode_display_name(VesselMode mode) {
    return (mode == VesselMode::AzipodTwin)
        ? "Азиподы PORT / STBD (NB 512, FAG ProCheck)"
        : "Классическая СЭУ (ГД + Валопровод, 9 систем)";
}

inline constexpr int kNumSensors = 9;
inline constexpr double kGToMs2 = 9.80665;

inline constexpr std::array<const char*, kNumSensors> kSensorKeys = {
    "sensor_1", "sensor_2", "sensor_3", "sensor_4", "sensor_5",
    "sensor_6", "sensor_7", "sensor_8", "sensor_9"
};

inline constexpr std::array<const char*, kNumSensors> kClassicDisplayOrder = {
    "sensor_7", "sensor_5", "sensor_1", "sensor_2", "sensor_6",
    "sensor_8", "sensor_3", "sensor_4", "sensor_9"
};

inline constexpr std::array<const char*, kNumSensors> kAzipodDisplayOrder = {
    "sensor_4", "sensor_2", "sensor_1", "sensor_3", "sensor_9",
    "sensor_7", "sensor_5", "sensor_6", "sensor_8"
};

struct BearingFactors {
    double bpfo = 8.98;
    double bpfi = 11.02;
    double bsf = 3.42;
    double ftf = 0.449;
};

struct SystemProfile {
    std::string sensor_key;
    std::string system_type;
    double nominal_rpm = 750.0;
    bool uses_main_rpm = true;
    BearingFactors bearing_factors;
    double iso_a_max = 1.8;
    double iso_b_max = 4.5;
    double iso_c_max = 11.2;
    std::string iso_standard_ref;
    std::string characteristic_label;
    std::string default_voyage_fault;
};

struct IsoThresholds {
    double a_max = 1.8;
    double b_max = 4.5;
    double c_max = 11.2;
};

const std::map<std::string, SystemProfile>& classic_system_profiles();
const std::map<std::string, SystemProfile>& azipod_system_profiles();

const std::map<std::string, std::string>& default_sensor_names(VesselMode mode);
const std::map<std::string, std::string>& default_sensor_short(VesselMode mode);
const std::map<std::string, std::string>& schematic_card_short(VesselMode mode);
const std::map<std::string, std::string>& channel_tile_labels(VesselMode mode);

const std::map<std::string, std::string>& fault_mode_names();
const std::vector<std::string>& fault_mode_keys();
std::string fault_mode_display_name(const std::string& mode_code);

struct HardwareConfig {
    double sample_rate_hz = 2000.0;
    double adc_vref = 2.5;
    int adc_gain = 1;
    double sensor_sensitivity_mv_per_g = 100.0;
    double zero_offset_v = 1.25;
    int propeller_blades = 4;
    int engine_cylinders = 6;
    int engine_strokes = 4;
    double zone_a_max_mms = 1.8;
    double zone_b_max_mms = 4.5;
    double zone_c_max_mms = 11.2;
    double dg_rpm = 1500.0;
    int dg_cylinders = 6;
    int dg_strokes = 4;
    double gearbox_ratio = 3.0;
    int gearbox_pinion_teeth = 24;
    double thruster_rpm = 900.0;
    int thruster_blades = 4;
    int thruster_bevel_teeth = 19;
    double pump_rpm = 1480.0;
    int pump_vanes = 6;
    double steering_rpm = 1450.0;
    int steering_pistons = 7;
    VesselMode vessel_mode = VesselMode::ClassicSeu;
    double azipod_stbd_rpm = 190.0;
    bool use_system_iso_zones = true;
    std::map<std::string, std::string> sensor_names;

    HardwareConfig();

    bool is_azipod_mode() const { return vessel_mode == VesselMode::AzipodTwin; }

    const std::map<std::string, std::string>& get_default_sensor_names() const;
    const std::map<std::string, std::string>& get_sensor_short() const;
    const std::map<std::string, std::string>& get_schematic_card_short() const;
    const std::map<std::string, std::string>& get_channel_tile_labels() const;
    std::array<const char*, kNumSensors> get_schematic_display_order() const;

    const SystemProfile& get_profile(const std::string& sensor_key) const;
    std::vector<std::string> get_allowed_fault_modes(const std::string& sensor_key) const;
    BearingFactors get_bearing_factors(const std::string& sensor_key) const;
    IsoThresholds get_iso_thresholds(const std::string& sensor_key) const;
    double get_channel_rpm(const std::string& sensor_key, double main_rpm) const;
    std::string get_sensor_name(const std::string& sensor_key) const;

    bool save_json(const std::filesystem::path& path) const;
    static HardwareConfig load_json(const std::filesystem::path& path);
};

} // namespace svg
