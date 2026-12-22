#pragma once

#include "svg_config.hpp"
#include "svg_simulator.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace svg {

struct X5Metadata {
    std::string side = "PORT";
    std::string timestamp;
    double rpm = 190.0;
    double fs = 2560.0;
    std::size_t n_samples = 0;
    std::vector<std::string> loaded_keys;
};

struct X5LoadResult {
    MeasurementFrame frame;
    double fs = 2560.0;
    X5Metadata meta;
};

struct ParquetLoadResult {
    MeasurementFrame frame;
    double fs = 2000.0;
};

struct SvgbEntryInfo {
    std::string id;
    std::string label;
    std::string side;
    std::string timestamp;
    std::string vessel_mode = "azipod_twin";
    double sample_rate_hz = 2560.0;
    double rpm = 190.0;
    double stbd_rpm = 190.0;
    double power_kw = 18000.0;
    std::size_t num_samples = 0;
    int active_channels = 0;
    std::vector<std::string> loaded_keys;
};

// Native Parquet reader (format_version 2.6, DATA_PAGE & DATA_PAGE_V2, SNAPPY/UNCOMPRESSED, PLAIN/RLE_DICTIONARY/RLE)
ParquetLoadResult load_parquet_measurement(const std::filesystem::path& path,
                                           double default_fs = 2000.0,
                                           double default_rpm = 750.0,
                                           const HardwareConfig* cfg = nullptr,
                                           bool auto_pair_azipod = true);

// Native FAG ProCheck .x5 ZIP+XML+BIN loader
X5LoadResult load_x5_measurement(const std::filesystem::path& archive_path,
                                   double default_rpm = 190.0);

// Native lossless .svgb container (single measurement or multi-entry NB 512 bundle)
bool save_svgb_measurement(const std::filesystem::path& path,
                           const MeasurementFrame& frame,
                           const std::string& entry_id = "measurement",
                           const std::string& label = "");
MeasurementFrame load_svgb_measurement(const std::filesystem::path& path,
                                       std::size_t entry_index = 0);
std::vector<SvgbEntryInfo> list_svgb_entries(const std::filesystem::path& path);
MeasurementFrame load_svgb_entry(const std::filesystem::path& path,
                                 const std::string& entry_id);

// UTF-8 BOM CSV reader / writer (Excel compatible)
bool save_csv_measurement(const std::filesystem::path& path,
                          const MeasurementFrame& frame);
MeasurementFrame load_csv_measurement(const std::filesystem::path& path,
                                      double default_fs = 2000.0,
                                      double default_rpm = 750.0,
                                      const HardwareConfig* cfg = nullptr);

// Auto-dispatch by extension (.svgb / .csv / .x5 / .parquet)
MeasurementFrame load_any_measurement(const std::filesystem::path& path,
                                      double default_fs = 2000.0,
                                      double default_rpm = 750.0,
                                      const HardwareConfig* cfg = nullptr);

// Resolve runtime data/config path relative to executable (with ../ fallback)
std::filesystem::path resolve_runtime_resource(const std::filesystem::path& relative_path);

} // namespace svg
