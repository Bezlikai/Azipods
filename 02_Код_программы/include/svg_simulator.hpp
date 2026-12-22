#pragma once

#include "svg_config.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace svg {

struct SimulationSettings {
    double rpm = 750.0;
    double power_kw = 4200.0;
    double running_hours = 12450.0;
    double engine_room_temp = 38.5;
    double duration_sec = 4.0;
    std::map<std::string, std::string> fault_modes;
    std::map<std::string, double> severities;
    std::optional<std::map<std::string, double>> channel_rpms;

    SimulationSettings();
    static SimulationSettings for_vessel_mode(VesselMode mode);
};

struct MeasurementFrame {
    std::vector<double> time_sec;
    std::map<std::string, std::vector<double>> channels;
    std::map<std::string, std::string> channel_modes;
    std::map<std::string, double> channel_rpms;
    double rpm = 750.0;
    double power_kw = 4200.0;
    double running_hours = 12450.0;
    double engine_room_temp = 38.5;
    double sample_rate_hz = 2000.0;
    std::string timestamp;
    std::string vessel_mode = "classic_seu";

    std::size_t num_samples() const { return time_sec.size(); }
    void ensure_all_channels(const HardwareConfig* cfg = nullptr);
};

struct VoyageStep {
    MeasurementFrame frame;
    SimulationSettings settings;
};

std::vector<double> generate_sensor_signal(const std::vector<double>& t,
                                           double fs,
                                           double rpm,
                                           const std::string& mode,
                                           double severity,
                                           const std::string& sensor_key,
                                           const HardwareConfig& cfg,
                                           std::mt19937_64& rng);

std::vector<double> generate_sensor_signal(const std::vector<double>& t,
                                           double fs,
                                           double rpm,
                                           const std::string& mode,
                                           double severity,
                                           const std::string& sensor_key,
                                           const HardwareConfig& cfg,
                                           std::uint64_t seed = 42ULL);

MeasurementFrame generate_frame(const SimulationSettings& settings,
                                const HardwareConfig& cfg,
                                const std::string& timestamp_str = "",
                                std::optional<std::uint64_t> seed = std::nullopt);

std::vector<VoyageStep> simulate_voyage_progression(const SimulationSettings& base_settings,
                                                    const HardwareConfig& cfg,
                                                    int steps = 24,
                                                    double hours_per_step = 12.0,
                                                    const std::string& degrading_sensor = "sensor_3",
                                                    const std::string& target_fault = "bearing",
                                                    double start_severity = 0.08,
                                                    double end_severity = 0.88);

// ADS1256 24-bit SPI ADC software channel model
double acceleration_to_adc_voltage(double acc_ms2, const HardwareConfig& cfg);
std::int32_t adc_voltage_to_code24(double voltage_v, const HardwareConfig& cfg);
std::int32_t acceleration_to_code24(double acc_ms2, const HardwareConfig& cfg);
double code24_to_adc_voltage(std::int32_t code24, const HardwareConfig& cfg);
double code24_to_acceleration(std::int32_t code24, const HardwareConfig& cfg);
std::vector<std::int32_t> quantize_signal_to_code24(const std::vector<double>& acc_ms2,
                                                    const HardwareConfig& cfg);
std::vector<double> reconstruct_signal_from_code24(const std::vector<std::int32_t>& codes,
                                                   const HardwareConfig& cfg);

} // namespace svg
