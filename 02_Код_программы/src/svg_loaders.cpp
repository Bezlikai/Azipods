#include "svg_loaders.hpp"

#include <miniz.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#endif

namespace svg {

namespace {

std::filesystem::path path_from_utf8(const std::string& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string path_to_utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string path_generic_utf8(const std::filesystem::path& p) {
    const auto u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::vector<std::uint8_t> read_file_bytes(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        throw std::runtime_error("Не удалось открыть файл: " + path.string());
    }
    const auto sz = ifs.tellg();
    if (sz < 0) {
        throw std::runtime_error("Ошибка определения размера файла: " + path.string());
    }
    std::vector<std::uint8_t> data(static_cast<std::size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(data.data()), sz)) {
        throw std::runtime_error("Ошибка чтения файла: " + path.string());
    }
    return data;
}

template <typename T>
T read_le(const std::uint8_t* p) {
    T val{};
    std::memcpy(&val, p, sizeof(T));
    return val;
}

template <typename T>
void append_le(std::vector<std::uint8_t>& out, T val) {
    const std::size_t pos = out.size();
    out.resize(pos + sizeof(T));
    std::memcpy(out.data() + pos, &val, sizeof(T));
}

std::string to_upper_ascii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string trim_ascii(const std::string& s) {
    std::size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    std::size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// ============================================================================
// Pure C++ Snappy Decompressor (block format used by Apache Parquet)
// ============================================================================
std::vector<std::uint8_t> snappy_decompress(const std::uint8_t* src, std::size_t src_len) {
    std::size_t pos = 0;
    auto read_varint = [&]() -> std::uint64_t {
        std::uint64_t res = 0;
        int shift = 0;
        while (pos < src_len && shift < 64) {
            const std::uint8_t b = src[pos++];
            res |= static_cast<std::uint64_t>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) return res;
            shift += 7;
        }
        throw std::runtime_error("Snappy: повреждён заголовок длины");
    };

    const std::uint64_t uncomp_len = read_varint();
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(uncomp_len));

    while (pos < src_len) {
        const std::uint8_t tag = src[pos++];
        const std::uint8_t type = tag & 0x03u;
        if (type == 0) {
            std::size_t len = (tag >> 2) + 1;
            if ((tag >> 2) >= 60) {
                const std::size_t extra_bytes = (tag >> 2) - 59;
                if (pos + extra_bytes > src_len) {
                    throw std::runtime_error("Snappy: выход за границы литерала");
                }
                std::size_t val = 0;
                for (std::size_t i = 0; i < extra_bytes; ++i) {
                    val |= static_cast<std::size_t>(src[pos++]) << (8 * i);
                }
                len = val + 1;
            }
            if (pos + len > src_len) {
                throw std::runtime_error("Snappy: усечённый литерал");
            }
            out.insert(out.end(), src + pos, src + pos + len);
            pos += len;
        } else {
            std::size_t len = 0;
            std::size_t offset = 0;
            if (type == 1) {
                if (pos >= src_len) throw std::runtime_error("Snappy: усечён copy-1");
                len = 4 + ((tag >> 2) & 0x07u);
                offset = (static_cast<std::size_t>(tag >> 5) << 8) | src[pos++];
            } else if (type == 2) {
                if (pos + 2 > src_len) throw std::runtime_error("Snappy: усечён copy-2");
                len = 1 + (tag >> 2);
                offset = static_cast<std::size_t>(src[pos]) | (static_cast<std::size_t>(src[pos + 1]) << 8);
                pos += 2;
            } else {
                if (pos + 4 > src_len) throw std::runtime_error("Snappy: усечён copy-4");
                len = 1 + (tag >> 2);
                offset = static_cast<std::size_t>(src[pos]) |
                         (static_cast<std::size_t>(src[pos + 1]) << 8) |
                         (static_cast<std::size_t>(src[pos + 2]) << 16) |
                         (static_cast<std::size_t>(src[pos + 3]) << 24);
                pos += 4;
            }
            if (offset == 0 || offset > out.size()) {
                throw std::runtime_error("Snappy: некорректное смещение копирования");
            }
            for (std::size_t i = 0; i < len; ++i) {
                out.push_back(out[out.size() - offset]);
            }
        }
    }
    if (out.size() != uncomp_len) {
        throw std::runtime_error("Snappy: несовпадение распакованной длины");
    }
    return out;
}

// ============================================================================
// Pure C++ Apache Parquet Reader (Thrift Compact + PLAIN / RLE_DICTIONARY / RLE)
// ============================================================================
struct ThriftReader {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;

    std::uint8_t read_u8() {
        if (pos >= size) throw std::runtime_error("Parquet Thrift: EOF");
        return data[pos++];
    }

    std::uint64_t read_varint() {
        std::uint64_t res = 0;
        int shift = 0;
        while (shift < 64) {
            const std::uint8_t b = read_u8();
            res |= static_cast<std::uint64_t>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) return res;
            shift += 7;
        }
        throw std::runtime_error("Parquet Thrift: varint overflow");
    }

    std::int64_t read_zigzag() {
        const std::uint64_t n = read_varint();
        return static_cast<std::int64_t>((n >> 1) ^ (~(n & 1ULL) + 1ULL));
    }

    std::string read_binary() {
        const std::size_t len = static_cast<std::size_t>(read_varint());
        if (pos + len > size) throw std::runtime_error("Parquet Thrift: binary EOF");
        std::string s(reinterpret_cast<const char*>(data + pos), len);
        pos += len;
        return s;
    }

    bool read_field_header(int& prev_id, int& field_id, int& type) {
        const std::uint8_t b = read_u8();
        if (b == 0) return false;
        const int delta = (b >> 4) & 0x0F;
        type = b & 0x0F;
        if (delta == 0) {
            field_id = static_cast<int>(read_zigzag());
        } else {
            field_id = prev_id + delta;
        }
        prev_id = field_id;
        return true;
    }

    std::pair<std::size_t, int> read_list_header() {
        const std::uint8_t h = read_u8();
        std::size_t sz = (h >> 4) & 0x0F;
        const int elem_type = h & 0x0F;
        if (sz == 15) {
            sz = static_cast<std::size_t>(read_varint());
        }
        return {sz, elem_type};
    }

    void skip_value(int type) {
        switch (type) {
            case 1: // BOOL_TRUE
            case 2: // BOOL_FALSE
                break;
            case 3: // BYTE
                read_u8();
                break;
            case 4: // I16
            case 5: // I32
            case 6: // I64
                read_varint();
                break;
            case 7: // DOUBLE
                if (pos + 8 > size) throw std::runtime_error("Parquet Thrift: double EOF");
                pos += 8;
                break;
            case 8: // BINARY
                read_binary();
                break;
            case 9:  // LIST
            case 10: // SET
            {
                auto [sz, elem_type] = read_list_header();
                for (std::size_t i = 0; i < sz; ++i) {
                    if (elem_type == 1 || elem_type == 2) {
                        read_u8();
                    } else {
                        skip_value(elem_type);
                    }
                }
                break;
            }
            case 11: // MAP
            {
                const std::size_t sz = static_cast<std::size_t>(read_varint());
                if (sz > 0) {
                    const std::uint8_t kv = read_u8();
                    const int kt = (kv >> 4) & 0x0F;
                    const int vt = kv & 0x0F;
                    for (std::size_t i = 0; i < sz; ++i) {
                        if (kt == 1 || kt == 2) read_u8(); else skip_value(kt);
                        if (vt == 1 || vt == 2) read_u8(); else skip_value(vt);
                    }
                }
                break;
            }
            case 12: // STRUCT
            {
                int prev = 0, fid = 0, ft = 0;
                while (read_field_header(prev, fid, ft)) {
                    skip_value(ft);
                }
                break;
            }
            default:
                throw std::runtime_error("Parquet Thrift: неизвестный тип поля");
        }
    }
};

struct ParquetSchemaElement {
    int type = -1; // 0=BOOL,1=INT32,2=INT64,3=INT96,4=FLOAT,5=DOUBLE,6=BYTE_ARRAY
    int repetition_type = 0; // 0=REQUIRED, 1=OPTIONAL, 2=REPEATED
    std::string name;
    int num_children = 0;
};

struct ParquetColumnMeta {
    int type = -1;
    std::vector<std::string> path_in_schema;
    int codec = 0; // 0=UNCOMPRESSED, 1=SNAPPY
    std::int64_t num_values = 0;
    std::int64_t total_compressed_size = 0;
    std::int64_t data_page_offset = 0;
    bool has_dictionary_page_offset = false;
    std::int64_t dictionary_page_offset = 0;
};

struct ParquetPageHeader {
    int type = 0; // 0=DATA_PAGE, 2=DICTIONARY_PAGE, 3=DATA_PAGE_V2
    std::int32_t uncompressed_page_size = 0;
    std::int32_t compressed_page_size = 0;
    // DATA_PAGE
    std::int32_t num_values = 0;
    int encoding = 0;
    // DICTIONARY_PAGE
    std::int32_t dict_num_values = 0;
    int dict_encoding = 0;
    // DATA_PAGE_V2
    std::int32_t v2_num_values = 0;
    std::int32_t v2_num_nulls = 0;
    std::int32_t v2_num_rows = 0;
    int v2_encoding = 0;
    std::int32_t v2_def_len = 0;
    std::int32_t v2_rep_len = 0;
    bool v2_is_compressed = true;
};

ParquetSchemaElement parse_schema_element(ThriftReader& tr) {
    ParquetSchemaElement el;
    int prev = 0, fid = 0, ft = 0;
    while (tr.read_field_header(prev, fid, ft)) {
        switch (fid) {
            case 1: el.type = static_cast<int>(tr.read_zigzag()); break;
            case 3: el.repetition_type = static_cast<int>(tr.read_zigzag()); break;
            case 4: el.name = tr.read_binary(); break;
            case 5: el.num_children = static_cast<int>(tr.read_zigzag()); break;
            default: tr.skip_value(ft); break;
        }
    }
    return el;
}

ParquetColumnMeta parse_column_meta(ThriftReader& tr) {
    ParquetColumnMeta meta;
    int prev = 0, fid = 0, ft = 0;
    while (tr.read_field_header(prev, fid, ft)) {
        switch (fid) {
            case 1: meta.type = static_cast<int>(tr.read_zigzag()); break;
            case 3: {
                auto [sz, et] = tr.read_list_header();
                (void)et;
                for (std::size_t i = 0; i < sz; ++i) {
                    meta.path_in_schema.push_back(tr.read_binary());
                }
                break;
            }
            case 4: meta.codec = static_cast<int>(tr.read_zigzag()); break;
            case 5: meta.num_values = tr.read_zigzag(); break;
            case 7: meta.total_compressed_size = tr.read_zigzag(); break;
            case 9: meta.data_page_offset = tr.read_zigzag(); break;
            case 11:
                meta.has_dictionary_page_offset = true;
                meta.dictionary_page_offset = tr.read_zigzag();
                break;
            default: tr.skip_value(ft); break;
        }
    }
    return meta;
}

ParquetPageHeader parse_page_header(ThriftReader& tr) {
    ParquetPageHeader ph;
    int prev = 0, fid = 0, ft = 0;
    while (tr.read_field_header(prev, fid, ft)) {
        switch (fid) {
            case 1: ph.type = static_cast<int>(tr.read_zigzag()); break;
            case 2: ph.uncompressed_page_size = static_cast<std::int32_t>(tr.read_zigzag()); break;
            case 3: ph.compressed_page_size = static_cast<std::int32_t>(tr.read_zigzag()); break;
            case 5: { // data_page_header
                int p2 = 0, f2 = 0, t2 = 0;
                while (tr.read_field_header(p2, f2, t2)) {
                    if (f2 == 1) ph.num_values = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 2) ph.encoding = static_cast<int>(tr.read_zigzag());
                    else tr.skip_value(t2);
                }
                break;
            }
            case 7: { // dictionary_page_header
                int p2 = 0, f2 = 0, t2 = 0;
                while (tr.read_field_header(p2, f2, t2)) {
                    if (f2 == 1) ph.dict_num_values = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 2) ph.dict_encoding = static_cast<int>(tr.read_zigzag());
                    else tr.skip_value(t2);
                }
                break;
            }
            case 8: { // data_page_header_v2
                int p2 = 0, f2 = 0, t2 = 0;
                while (tr.read_field_header(p2, f2, t2)) {
                    if (f2 == 1) ph.v2_num_values = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 2) ph.v2_num_nulls = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 3) ph.v2_num_rows = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 4) ph.v2_encoding = static_cast<int>(tr.read_zigzag());
                    else if (f2 == 5) ph.v2_def_len = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 6) ph.v2_rep_len = static_cast<std::int32_t>(tr.read_zigzag());
                    else if (f2 == 7) ph.v2_is_compressed = (t2 == 1);
                    else tr.skip_value(t2);
                }
                break;
            }
            default: tr.skip_value(ft); break;
        }
    }
    return ph;
}

int bit_width_for_max(int max_val) {
    int bits = 0;
    while ((1 << bits) <= max_val) ++bits;
    return bits;
}

std::vector<std::uint32_t> decode_rle_bitpacked(const std::uint8_t* buf, std::size_t buf_len,
                                                int bit_width, std::size_t count) {
    std::vector<std::uint32_t> out;
    out.reserve(count);
    if (bit_width == 0) {
        out.assign(count, 0u);
        return out;
    }

    std::size_t pos = 0;
    auto read_uleb = [&]() -> std::uint32_t {
        std::uint32_t res = 0;
        int shift = 0;
        while (pos < buf_len && shift < 32) {
            const std::uint8_t b = buf[pos++];
            res |= static_cast<std::uint32_t>(b & 0x7Fu) << shift;
            if ((b & 0x80u) == 0) return res;
            shift += 7;
        }
        return res;
    };

    const std::size_t byte_width = static_cast<std::size_t>((bit_width + 7) / 8);
    const std::uint32_t mask = (bit_width >= 32) ? 0xFFFFFFFFu : ((1u << bit_width) - 1u);

    while (out.size() < count && pos < buf_len) {
        const std::uint32_t header = read_uleb();
        if ((header & 1u) == 0) {
            const std::size_t run_len = header >> 1;
            std::uint32_t val = 0;
            for (std::size_t b = 0; b < byte_width && pos < buf_len; ++b) {
                val |= static_cast<std::uint32_t>(buf[pos++]) << (8 * b);
            }
            const std::size_t take = std::min(run_len, count - out.size());
            out.insert(out.end(), take, val & mask);
        } else {
            const std::size_t num_groups = header >> 1;
            const std::size_t num_vals = num_groups * 8;
            const std::size_t bytes_needed = (num_vals * static_cast<std::size_t>(bit_width) + 7) / 8;
            if (pos + bytes_needed > buf_len) break;

            std::size_t bit_pos = 0;
            const std::size_t take = std::min(num_vals, count - out.size());
            for (std::size_t i = 0; i < take; ++i) {
                std::uint32_t val = 0;
                for (int b = 0; b < bit_width; ++b) {
                    const std::size_t byte_idx = pos + (bit_pos >> 3);
                    const std::size_t bit_idx = bit_pos & 7;
                    const std::uint32_t bit = (buf[byte_idx] >> bit_idx) & 1u;
                    val |= (bit << b);
                    ++bit_pos;
                }
                out.push_back(val);
            }
            pos += bytes_needed;
        }
    }
    while (out.size() < count) out.push_back(0u);
    return out;
}

struct DecodedColumn {
    std::string name;
    int type = -1;
    std::vector<double> num_vals;
    std::vector<std::string> str_vals;
};

struct ParsedParquetTable {
    std::int64_t num_rows = 0;
    std::vector<DecodedColumn> columns;

    const DecodedColumn* find_col(const std::string& name) const {
        for (const auto& c : columns) {
            if (c.name == name) return &c;
        }
        return nullptr;
    }
};

ParsedParquetTable parse_parquet_bytes(const std::vector<std::uint8_t>& data) {
    if (data.size() < 12 ||
        std::memcmp(data.data(), "PAR1", 4) != 0 ||
        std::memcmp(data.data() + data.size() - 4, "PAR1", 4) != 0) {
        throw std::runtime_error("Неверный заголовок/магическая сигнатура Parquet (PAR1)");
    }

    const std::uint32_t footer_len = read_le<std::uint32_t>(data.data() + data.size() - 8);
    if (footer_len + 8 > data.size() - 4) {
        throw std::runtime_error("Некорректная длина метаданных Parquet");
    }
    const std::size_t footer_off = data.size() - 8 - footer_len;

    ThriftReader tr{data.data() + footer_off, footer_len, 0};

    std::vector<ParquetSchemaElement> schema;
    std::int64_t total_rows = 0;
    std::vector<std::vector<ParquetColumnMeta>> row_groups;

    int prev = 0, fid = 0, ft = 0;
    while (tr.read_field_header(prev, fid, ft)) {
        switch (fid) {
            case 2: { // schema
                auto [sz, et] = tr.read_list_header();
                (void)et;
                schema.reserve(sz);
                for (std::size_t i = 0; i < sz; ++i) {
                    schema.push_back(parse_schema_element(tr));
                }
                break;
            }
            case 3:
                total_rows = tr.read_zigzag();
                break;
            case 4: { // row_groups
                auto [sz, et] = tr.read_list_header();
                (void)et;
                for (std::size_t rg = 0; rg < sz; ++rg) {
                    std::vector<ParquetColumnMeta> rg_cols;
                    int p2 = 0, f2 = 0, t2 = 0;
                    while (tr.read_field_header(p2, f2, t2)) {
                        if (f2 == 1) {
                            auto [csz, cet] = tr.read_list_header();
                            (void)cet;
                            for (std::size_t c = 0; c < csz; ++c) {
                                int p3 = 0, f3 = 0, t3 = 0;
                                while (tr.read_field_header(p3, f3, t3)) {
                                    if (f3 == 3) {
                                        rg_cols.push_back(parse_column_meta(tr));
                                    } else {
                                        tr.skip_value(t3);
                                    }
                                }
                            }
                        } else {
                            tr.skip_value(t2);
                        }
                    }
                    row_groups.push_back(std::move(rg_cols));
                }
                break;
            }
            default:
                tr.skip_value(ft);
                break;
        }
    }

    // Compute max_def_level & max_rep_level for leaf columns by DFS over schema
    struct LeafLevels {
        int max_def = 0;
        int max_rep = 0;
    };
    std::map<std::string, LeafLevels> col_levels;
    std::size_t s_idx = 0;
    auto walk_schema = [&](auto& self, int def_lvl, int rep_lvl, bool is_root) -> void {
        if (s_idx >= schema.size()) return;
        const auto& el = schema[s_idx++];
        int cur_def = def_lvl;
        int cur_rep = rep_lvl;
        if (!is_root) {
            if (el.repetition_type == 1) cur_def += 1;
            else if (el.repetition_type == 2) { cur_def += 1; cur_rep += 1; }
        }
        if (el.num_children <= 0) {
            if (!is_root) {
                col_levels[el.name] = {cur_def, cur_rep};
            }
        } else {
            for (int c = 0; c < el.num_children; ++c) {
                self(self, cur_def, cur_rep, false);
            }
        }
    };
    if (!schema.empty()) {
        walk_schema(walk_schema, 0, 0, true);
    }

    ParsedParquetTable table;
    table.num_rows = total_rows;

    auto decompress_buf = [](int codec, const std::uint8_t* src, std::size_t src_sz, std::size_t expected_sz) -> std::vector<std::uint8_t> {
        if (codec == 0) {
            return std::vector<std::uint8_t>(src, src + src_sz);
        }
        if (codec == 1) {
            auto out = snappy_decompress(src, src_sz);
            (void)expected_sz;
            return out;
        }
        throw std::runtime_error("Неподдерживаемый кодек сжатия Parquet (поддерживаются UNCOMPRESSED / SNAPPY)");
    };

    auto decode_plain_values = [](int physical_type, const std::uint8_t* buf, std::size_t len,
                                  std::size_t count, std::vector<double>& nums, std::vector<std::string>& strs) {
        std::size_t p = 0;
        if (physical_type == 5) { // DOUBLE
            for (std::size_t i = 0; i < count && p + 8 <= len; ++i, p += 8) {
                nums.push_back(read_le<double>(buf + p));
            }
        } else if (physical_type == 4) { // FLOAT
            for (std::size_t i = 0; i < count && p + 4 <= len; ++i, p += 4) {
                nums.push_back(static_cast<double>(read_le<float>(buf + p)));
            }
        } else if (physical_type == 2) { // INT64
            for (std::size_t i = 0; i < count && p + 8 <= len; ++i, p += 8) {
                nums.push_back(static_cast<double>(read_le<std::int64_t>(buf + p)));
            }
        } else if (physical_type == 1) { // INT32
            for (std::size_t i = 0; i < count && p + 4 <= len; ++i, p += 4) {
                nums.push_back(static_cast<double>(read_le<std::int32_t>(buf + p)));
            }
        } else if (physical_type == 6) { // BYTE_ARRAY
            for (std::size_t i = 0; i < count && p + 4 <= len; ++i) {
                const std::uint32_t slen = read_le<std::uint32_t>(buf + p);
                p += 4;
                const std::size_t take = std::min<std::size_t>(slen, len - p);
                strs.emplace_back(reinterpret_cast<const char*>(buf + p), take);
                p += take;
            }
        }
    };

    for (const auto& rg : row_groups) {
        for (std::size_t c_idx = 0; c_idx < rg.size(); ++c_idx) {
            const auto& cm = rg[c_idx];
            const std::string col_name = cm.path_in_schema.empty() ? ("col_" + std::to_string(c_idx)) : cm.path_in_schema.back();

            DecodedColumn* target_col = nullptr;
            for (auto& existing : table.columns) {
                if (existing.name == col_name) {
                    target_col = &existing;
                    break;
                }
            }
            if (!target_col) {
                table.columns.push_back({col_name, cm.type, {}, {}});
                target_col = &table.columns.back();
            }

            const LeafLevels lvls = col_levels.count(col_name) ? col_levels[col_name] : LeafLevels{1, 0};

            std::size_t off = cm.has_dictionary_page_offset
                ? static_cast<std::size_t>(std::min(cm.dictionary_page_offset, cm.data_page_offset))
                : static_cast<std::size_t>(cm.data_page_offset);
            const std::size_t chunk_end = std::min<std::size_t>(footer_off, off + static_cast<std::size_t>(cm.total_compressed_size));

            std::vector<double> dict_nums;
            std::vector<std::string> dict_strs;
            std::int64_t values_read = 0;

            while (off < chunk_end && values_read < cm.num_values) {
                ThriftReader hdr_tr{data.data(), chunk_end, off};
                const ParquetPageHeader ph = parse_page_header(hdr_tr);
                off = hdr_tr.pos;

                const std::size_t comp_sz = static_cast<std::size_t>(ph.compressed_page_size);
                if (off + comp_sz > chunk_end) break;
                const std::uint8_t* page_ptr = data.data() + off;
                off += comp_sz;

                if (ph.type == 2) { // DICTIONARY_PAGE
                    auto uncomp = decompress_buf(cm.codec, page_ptr, comp_sz, static_cast<std::size_t>(ph.uncompressed_page_size));
                    dict_nums.clear();
                    dict_strs.clear();
                    decode_plain_values(cm.type, uncomp.data(), uncomp.size(),
                                        static_cast<std::size_t>(ph.dict_num_values), dict_nums, dict_strs);
                    continue;
                }

                std::vector<std::uint8_t> payload;
                std::vector<std::uint32_t> def_levels;
                std::size_t page_n = 0;
                int encoding = 0;
                std::size_t payload_off = 0;

                if (ph.type == 0) { // DATA_PAGE
                    payload = decompress_buf(cm.codec, page_ptr, comp_sz, static_cast<std::size_t>(ph.uncompressed_page_size));
                    page_n = static_cast<std::size_t>(ph.num_values);
                    encoding = ph.encoding;
                    if (lvls.max_rep > 0 && payload_off + 4 <= payload.size()) {
                        const std::uint32_t rep_len = read_le<std::uint32_t>(payload.data() + payload_off);
                        payload_off += 4 + std::min<std::size_t>(rep_len, payload.size() - payload_off - 4);
                    }
                    if (lvls.max_def > 0 && payload_off + 4 <= payload.size()) {
                        const std::uint32_t def_len = read_le<std::uint32_t>(payload.data() + payload_off);
                        payload_off += 4;
                        const std::size_t take = std::min<std::size_t>(def_len, payload.size() - payload_off);
                        def_levels = decode_rle_bitpacked(payload.data() + payload_off, take, bit_width_for_max(lvls.max_def), page_n);
                        payload_off += take;
                    } else {
                        def_levels.assign(page_n, static_cast<std::uint32_t>(lvls.max_def));
                    }
                } else if (ph.type == 3) { // DATA_PAGE_V2
                    page_n = static_cast<std::size_t>(ph.v2_num_values);
                    encoding = ph.v2_encoding;
                    std::size_t p_off = 0;
                    if (ph.v2_rep_len > 0) {
                        p_off += std::min<std::size_t>(static_cast<std::size_t>(ph.v2_rep_len), comp_sz - p_off);
                    }
                    if (lvls.max_def > 0 && ph.v2_def_len > 0) {
                        const std::size_t take = std::min<std::size_t>(static_cast<std::size_t>(ph.v2_def_len), comp_sz - p_off);
                        def_levels = decode_rle_bitpacked(page_ptr + p_off, take, bit_width_for_max(lvls.max_def), page_n);
                        p_off += take;
                    } else {
                        def_levels.assign(page_n, static_cast<std::uint32_t>(lvls.max_def));
                    }
                    const std::size_t rem_sz = comp_sz - p_off;
                    if (ph.v2_is_compressed && cm.codec != 0) {
                        const std::size_t exp_rem = static_cast<std::size_t>(std::max<std::int32_t>(0, ph.uncompressed_page_size - ph.v2_rep_len - ph.v2_def_len));
                        payload = decompress_buf(cm.codec, page_ptr + p_off, rem_sz, exp_rem);
                    } else {
                        payload.assign(page_ptr + p_off, page_ptr + comp_sz);
                    }
                    payload_off = 0;
                } else {
                    continue;
                }

                std::size_t non_null = 0;
                for (std::uint32_t dl : def_levels) {
                    if (static_cast<int>(dl) == lvls.max_def) ++non_null;
                }

                std::vector<double> page_nums;
                std::vector<std::string> page_strs;
                const std::uint8_t* val_ptr = payload.data() + payload_off;
                const std::size_t val_len = (payload_off <= payload.size()) ? (payload.size() - payload_off) : 0;

                if (encoding == 0) { // PLAIN
                    decode_plain_values(cm.type, val_ptr, val_len, non_null, page_nums, page_strs);
                } else if (encoding == 8 || encoding == 2) { // RLE_DICTIONARY or PLAIN_DICTIONARY
                    if (val_len > 0 && non_null > 0) {
                        const int bw = static_cast<int>(val_ptr[0]);
                        auto indices = decode_rle_bitpacked(val_ptr + 1, val_len - 1, bw, non_null);
                        if (cm.type == 6) {
                            page_strs.reserve(non_null);
                            for (std::uint32_t idx : indices) {
                                page_strs.push_back(idx < dict_strs.size() ? dict_strs[idx] : "");
                            }
                        } else {
                            page_nums.reserve(non_null);
                            for (std::uint32_t idx : indices) {
                                page_nums.push_back(idx < dict_nums.size() ? dict_nums[idx] : 0.0);
                            }
                        }
                    }
                } else if (encoding == 3) { // RLE
                    if (val_len >= 4) {
                        const std::uint32_t rle_len = read_le<std::uint32_t>(val_ptr);
                        const std::size_t take = std::min<std::size_t>(rle_len, val_len - 4);
                        auto bits = decode_rle_bitpacked(val_ptr + 4, take, 1, non_null);
                        for (std::uint32_t b : bits) page_nums.push_back(static_cast<double>(b));
                    }
                }

                std::size_t val_i = 0;
                for (std::size_t i = 0; i < page_n; ++i) {
                    const bool present = (static_cast<int>(def_levels[i]) == lvls.max_def);
                    if (cm.type == 6) {
                        target_col->str_vals.push_back((present && val_i < page_strs.size()) ? page_strs[val_i++] : "");
                    } else {
                        target_col->num_vals.push_back((present && val_i < page_nums.size()) ? page_nums[val_i++] : 0.0);
                    }
                }
                values_read += static_cast<std::int64_t>(page_n);
            }
        }
    }

    return table;
}

// ============================================================================
// XML & Date Helpers for .x5 ProCheck Archives
// ============================================================================
std::string excel_date_to_str(const std::string& excel_date_str) {
    try {
        std::size_t idx = 0;
        const double days = std::stod(excel_date_str, &idx);
        (void)idx;
        // 1899-12-30 UTC baseline via civil time calculation (no timezone shift)
        const std::int64_t total_sec = static_cast<std::int64_t>(std::llround(days * 86400.0));
        const std::int64_t days_from_epoch = total_sec / 86400 - 25569; // 1970-01-01 - 1899-12-30 = 25569 days
        std::int64_t rem = total_sec % 86400;
        if (rem < 0) {
            rem += 86400;
        }
        const std::time_t tt = static_cast<std::time_t>(days_from_epoch * 86400 + rem);
        std::tm tm_buf{};
#ifdef _WIN32
        gmtime_s(&tm_buf, &tt);
#else
        gmtime_r(&tt, &tm_buf);
#endif
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                      tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                      tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
        return std::string(buf);
    } catch (...) {
        return excel_date_str;
    }
}

std::string extract_xml_attr(const std::string& tag, const std::string& attr_name) {
    std::size_t pos = 0;
    while (pos < tag.size()) {
        const std::size_t found = tag.find(attr_name, pos);
        if (found == std::string::npos) return "";
        if (found > 0 && !std::isspace(static_cast<unsigned char>(tag[found - 1]))) {
            pos = found + attr_name.size();
            continue;
        }
        std::size_t p = found + attr_name.size();
        while (p < tag.size() && std::isspace(static_cast<unsigned char>(tag[p]))) ++p;
        if (p >= tag.size() || tag[p] != '=') {
            pos = found + attr_name.size();
            continue;
        }
        ++p;
        while (p < tag.size() && std::isspace(static_cast<unsigned char>(tag[p]))) ++p;
        if (p >= tag.size()) return "";
        const char quote = tag[p];
        if (quote != '"' && quote != '\'') {
            pos = found + attr_name.size();
            continue;
        }
        ++p;
        const std::size_t end_q = tag.find(quote, p);
        if (end_q == std::string::npos) return "";
        return tag.substr(p, end_q - p);
    }
    return "";
}

bool is_numeric_string(const std::string& s) {
    if (s.empty()) return false;
    int dots = 0;
    for (char c : s) {
        if (c == '.') {
            if (++dots > 1) return false;
        } else if (!std::isdigit(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    return true;
}

// ============================================================================
// zlib Helpers (via miniz)
// ============================================================================
std::vector<std::uint8_t> zlib_compress_bytes(const std::uint8_t* data, std::size_t len) {
    mz_ulong dst_len = mz_compressBound(static_cast<mz_ulong>(len));
    std::vector<std::uint8_t> out(dst_len);
    const int status = mz_compress2(out.data(), &dst_len, data, static_cast<mz_ulong>(len), MZ_DEFAULT_LEVEL);
    if (status != MZ_OK) {
        throw std::runtime_error("Ошибка сжатия zlib");
    }
    out.resize(dst_len);
    return out;
}

std::vector<std::uint8_t> zlib_decompress_bytes(const std::uint8_t* data, std::size_t comp_len, std::size_t uncomp_len) {
    std::vector<std::uint8_t> out(uncomp_len);
    mz_ulong dst_len = static_cast<mz_ulong>(uncomp_len);
    const int status = mz_uncompress(out.data(), &dst_len, data, static_cast<mz_ulong>(comp_len));
    if (status != MZ_OK) {
        throw std::runtime_error("Ошибка распаковки zlib");
    }
    out.resize(dst_len);
    return out;
}

// ============================================================================
// .svgb Internal Index Entry
// ============================================================================
struct SvgbRawEntry {
    SvgbEntryInfo info;
    double running_hours = 0.0;
    double engine_room_temp = 29.5;
    std::array<std::string, kNumSensors> channel_modes;
    std::array<double, kNumSensors> channel_rpms{};
    std::uint64_t blob_offset = 0;
    std::uint64_t blob_compressed_size = 0;
    std::uint64_t blob_uncompressed_size = 0;
};

std::vector<SvgbRawEntry> read_svgb_index_raw(const std::filesystem::path& path, std::ifstream& ifs) {
    ifs.open(path, std::ios::binary);
    if (!ifs.is_open()) {
        throw std::runtime_error("Не удалось открыть контейнер .svgb: " + path.string());
    }
    std::uint8_t hdr[20]{};
    if (!ifs.read(reinterpret_cast<char*>(hdr), 20) || std::memcmp(hdr, "SVGB", 4) != 0) {
        throw std::runtime_error("Некорректный заголовок контейнера .svgb");
    }
    const std::uint32_t version = read_le<std::uint32_t>(hdr + 4);
    if (version != 1) {
        throw std::runtime_error("Неподдерживаемая версия контейнера .svgb");
    }
    const std::uint64_t index_offset = read_le<std::uint64_t>(hdr + 12);
    ifs.seekg(static_cast<std::streamoff>(index_offset), std::ios::beg);

    std::uint8_t idx_hdr[8]{};
    if (!ifs.read(reinterpret_cast<char*>(idx_hdr), 8)) {
        throw std::runtime_error("Ошибка чтения индекса .svgb");
    }
    const std::uint32_t comp_len = read_le<std::uint32_t>(idx_hdr);
    const std::uint32_t uncomp_len = read_le<std::uint32_t>(idx_hdr + 4);
    std::vector<std::uint8_t> comp_json(comp_len);
    if (!ifs.read(reinterpret_cast<char*>(comp_json.data()), comp_len)) {
        throw std::runtime_error("Ошибка чтения сжатого индекса .svgb");
    }
    auto json_bytes = zlib_decompress_bytes(comp_json.data(), comp_len, uncomp_len);
    auto j = nlohmann::json::parse(json_bytes.begin(), json_bytes.end());
    if (!j.is_array()) {
        throw std::runtime_error("Некорректная структура индекса .svgb");
    }

    std::vector<SvgbRawEntry> entries;
    entries.reserve(j.size());
    for (const auto& item : j) {
        SvgbRawEntry e;
        e.info.id = item.value("id", "");
        e.info.label = item.value("label", "");
        e.info.side = item.value("side", "");
        e.info.timestamp = item.value("timestamp", "");
        e.info.vessel_mode = item.value("vessel_mode", "azipod_twin");
        e.info.sample_rate_hz = item.value("sample_rate_hz", 2560.0);
        e.info.rpm = item.value("rpm", 190.0);
        e.info.stbd_rpm = item.value("stbd_rpm", e.info.rpm);
        e.info.power_kw = item.value("power_kw", 18000.0);
        e.info.num_samples = item.value("num_samples", std::size_t(0));
        e.running_hours = item.value("running_hours", 0.0);
        e.engine_room_temp = item.value("engine_room_temp", 29.5);
        e.blob_offset = item.value("blob_offset", std::uint64_t(0));
        e.blob_compressed_size = item.value("blob_compressed_size", std::uint64_t(0));
        e.blob_uncompressed_size = item.value("blob_uncompressed_size", std::uint64_t(0));

        const auto& modes_arr = item.at("channel_modes");
        const auto& rpms_arr = item.at("channel_rpms");
        int active_cnt = 0;
        for (int i = 0; i < kNumSensors; ++i) {
            e.channel_modes[static_cast<std::size_t>(i)] = modes_arr.at(static_cast<std::size_t>(i)).get<std::string>();
            e.channel_rpms[static_cast<std::size_t>(i)] = rpms_arr.at(static_cast<std::size_t>(i)).get<double>();
            if (e.channel_modes[static_cast<std::size_t>(i)] != "empty") {
                ++active_cnt;
                e.info.loaded_keys.push_back(kSensorKeys[static_cast<std::size_t>(i)]);
            }
        }
        e.info.active_channels = active_cnt;
        entries.push_back(std::move(e));
    }
    return entries;
}

MeasurementFrame decode_svgb_entry_blob(std::ifstream& ifs, const SvgbRawEntry& entry) {
    ifs.seekg(static_cast<std::streamoff>(entry.blob_offset), std::ios::beg);
    std::vector<std::uint8_t> comp_blob(static_cast<std::size_t>(entry.blob_compressed_size));
    if (entry.blob_compressed_size > 0 &&
        !ifs.read(reinterpret_cast<char*>(comp_blob.data()), static_cast<std::streamsize>(entry.blob_compressed_size))) {
        throw std::runtime_error("Ошибка чтения блока сигнала .svgb");
    }
    auto raw_blob = zlib_decompress_bytes(comp_blob.data(), comp_blob.size(),
                                          static_cast<std::size_t>(entry.blob_uncompressed_size));

    const std::size_t n = entry.info.num_samples;
    const double fs = (entry.info.sample_rate_hz > 0.0) ? entry.info.sample_rate_hz : 2560.0;

    MeasurementFrame frame;
    frame.time_sec.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        frame.time_sec[i] = static_cast<double>(i) / fs;
    }
    frame.rpm = entry.info.rpm;
    frame.power_kw = entry.info.power_kw;
    frame.running_hours = entry.running_hours;
    frame.engine_room_temp = entry.engine_room_temp;
    frame.sample_rate_hz = fs;
    frame.timestamp = entry.info.timestamp;
    frame.vessel_mode = entry.info.vessel_mode;

    std::size_t byte_off = 0;
    const std::size_t ch_bytes = n * sizeof(double);
    for (int i = 0; i < kNumSensors; ++i) {
        const std::string key = kSensorKeys[static_cast<std::size_t>(i)];
        const std::string& mode = entry.channel_modes[static_cast<std::size_t>(i)];
        frame.channel_modes[key] = mode;
        frame.channel_rpms[key] = entry.channel_rpms[static_cast<std::size_t>(i)];
        if (mode != "empty" && byte_off + ch_bytes <= raw_blob.size()) {
            std::vector<double> ch(n);
            std::memcpy(ch.data(), raw_blob.data() + byte_off, ch_bytes);
            frame.channels[key] = std::move(ch);
            byte_off += ch_bytes;
        } else {
            frame.channels[key] = std::vector<double>(n, 0.0);
        }
    }
    return frame;
}

std::vector<std::string> parse_csv_line(const std::string& line) {
    std::vector<std::string> fields;
    std::string cur;
    bool in_quotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur.push_back('"');
                    ++i;
                } else {
                    in_quotes = false;
                }
            } else {
                cur.push_back(c);
            }
        } else {
            if (c == '"') {
                in_quotes = true;
            } else if (c == ',') {
                fields.push_back(cur);
                cur.clear();
            } else if (c != '\r') {
                cur.push_back(c);
            }
        }
    }
    fields.push_back(cur);
    return fields;
}

std::string csv_escape(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) {
        return s;
    }
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

} // namespace

// ============================================================================
// Public Loader API
// ============================================================================

ParquetLoadResult load_parquet_measurement(const std::filesystem::path& path,
                                           double default_fs,
                                           double default_rpm,
                                           const HardwareConfig* cfg,
                                           bool auto_pair_azipod) {
    const auto bytes = read_file_bytes(path);
    const auto table = parse_parquet_bytes(bytes);

    // Variant 1: 9-channel or legacy 4-channel Parquet
    if (const auto* s1_col = table.find_col("sensor_1")) {
        const std::size_t n = s1_col->num_vals.size();
        MeasurementFrame out;
        if (const auto* t_col = table.find_col("time_sec")) {
            out.time_sec = t_col->num_vals;
        } else {
            out.time_sec.resize(n);
            for (std::size_t i = 0; i < n; ++i) out.time_sec[i] = static_cast<double>(i) / default_fs;
        }

        double fs = default_fs;
        if (const auto* fs_col = table.find_col("sample_rate_hz"); fs_col && !fs_col->num_vals.empty()) {
            fs = fs_col->num_vals[0];
        }
        if (out.time_sec.size() > 2) {
            const double dt = out.time_sec[1] - out.time_sec[0];
            if (dt > 0.0) {
                fs = std::round((1.0 / dt) * 100.0) / 100.0;
            }
        }
        out.sample_rate_hz = fs;

        if (const auto* rpm_col = table.find_col("rpm"); rpm_col && !rpm_col->num_vals.empty()) {
            out.rpm = rpm_col->num_vals[0];
        } else {
            out.rpm = default_rpm;
        }
        if (const auto* p_col = table.find_col("power_kw"); p_col && !p_col->num_vals.empty()) {
            out.power_kw = p_col->num_vals[0];
        }
        if (const auto* h_col = table.find_col("running_hours"); h_col && !h_col->num_vals.empty()) {
            out.running_hours = h_col->num_vals[0];
        }
        if (const auto* temp_col = table.find_col("engine_room_temp"); temp_col && !temp_col->num_vals.empty()) {
            out.engine_room_temp = temp_col->num_vals[0];
        }
        if (const auto* vm_col = table.find_col("vessel_mode"); vm_col && !vm_col->str_vals.empty()) {
            out.vessel_mode = vm_col->str_vals[0];
        }
        if (const auto* ts_col = table.find_col("timestamp"); ts_col && !ts_col->str_vals.empty()) {
            out.timestamp = ts_col->str_vals[0];
        }

        for (const char* k : kSensorKeys) {
            const std::string key(k);
            if (const auto* col = table.find_col(key)) {
                out.channels[key] = col->num_vals;
            }
            if (const auto* m_col = table.find_col(key + "_mode"); m_col && !m_col->str_vals.empty()) {
                out.channel_modes[key] = m_col->str_vals[0];
            }
            if (const auto* r_col = table.find_col(key + "_rpm"); r_col && !r_col->num_vals.empty()) {
                out.channel_rpms[key] = r_col->num_vals[0];
            }
        }
        out.ensure_all_channels(cfg);
        return {std::move(out), fs};
    }

    // Variant 2: Single-channel NB 512 signal column (units: g -> m/s^2)
    if (const auto* sig_col = table.find_col("signal")) {
        const double fs_real = 2560.0;
        const std::size_t n = sig_col->num_vals.size();
        std::vector<double> sig(n);
        for (std::size_t i = 0; i < n; ++i) {
            sig[i] = sig_col->num_vals[i] * kGToMs2;
        }

        MeasurementFrame out;
        out.time_sec.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            out.time_sec[i] = static_cast<double>(i) / fs_real;
        }
        out.sample_rate_hz = fs_real;

        std::string norm_path = path_generic_utf8(path);
        std::regex side_re(R"(/(PORT|STBD)/sensor_([1-4])/(.*)$)", std::regex_constants::icase);
        std::smatch match;

        if (auto_pair_azipod && std::regex_search(norm_path, match, side_re)) {
            const std::string side = to_upper_ascii(match[1].str());
            const int matched_snum = std::stoi(match[2].str());
            const std::string rel_sub = match[3].str();
            const std::filesystem::path signals_root = path_from_utf8(norm_path.substr(0, static_cast<std::size_t>(match.position())));
            const std::filesystem::path bname = path.filename();
            const double base_rpm = (default_rpm >= 80.0 && default_rpm <= 300.0) ? default_rpm : 190.0;

            std::map<std::string, std::vector<double>> loaded_signals;
            const std::pair<std::string, int> sides[] = {{"PORT", 0}, {"STBD", 4}};
            for (const auto& [target_side, key_offset] : sides) {
                for (int s_num = 1; s_num <= 4; ++s_num) {
                    const std::string target_key = "sensor_" + std::to_string(s_num + key_offset);
                    const std::filesystem::path sensor_dir = signals_root / target_side / ("sensor_" + std::to_string(s_num));
                    std::filesystem::path chosen = sensor_dir / path_from_utf8(rel_sub);

                    std::error_code ec;
                    if (!std::filesystem::is_regular_file(chosen, ec)) {
                        chosen.clear();
                        if (std::filesystem::is_directory(sensor_dir, ec)) {
                            for (const auto& entry : std::filesystem::recursive_directory_iterator(sensor_dir, ec)) {
                                if (entry.is_regular_file(ec) && entry.path().filename() == bname) {
                                    chosen = entry.path();
                                    break;
                                }
                            }
                        }
                    }

                    if (!chosen.empty()) {
                        try {
                            const auto sub_bytes = read_file_bytes(chosen);
                            const auto sub_table = parse_parquet_bytes(sub_bytes);
                            if (const auto* sc = sub_table.find_col("signal"); sc && sc->num_vals.size() == n) {
                                std::vector<double> arr(n);
                                for (std::size_t i = 0; i < n; ++i) {
                                    arr[i] = sc->num_vals[i] * kGToMs2;
                                }
                                loaded_signals[target_key] = std::move(arr);
                            }
                        } catch (...) {
                        }
                    }
                }
            }

            const std::string detected_ch = "sensor_" + std::to_string(matched_snum + (side == "STBD" ? 4 : 0));
            if (loaded_signals.find(detected_ch) == loaded_signals.end()) {
                loaded_signals[detected_ch] = std::move(sig);
            }

            for (const char* k : kSensorKeys) {
                const std::string key(k);
                auto it = loaded_signals.find(key);
                if (it != loaded_signals.end()) {
                    out.channels[key] = std::move(it->second);
                    out.channel_modes[key] = "real_signal";
                } else {
                    out.channels[key] = std::vector<double>(n, 0.0);
                    out.channel_modes[key] = "empty";
                }
                out.channel_rpms[key] = (key == "sensor_9") ? 750.0 : base_rpm;
            }
            out.rpm = base_rpm;
            out.power_kw = 18000.0;
            out.running_hours = 0.0;
            out.engine_room_temp = 29.5;
            out.vessel_mode = "azipod_twin";
            out.timestamp = side + " | " + path_to_utf8(bname);
            return {std::move(out), fs_real};
        }

        std::string detected_ch = "sensor_1";
        for (const char* k : kSensorKeys) {
            const std::string needle = std::string("/") + k + "/";
            if (norm_path.find(needle) != std::string::npos) {
                detected_ch = k;
                break;
            }
        }

        for (const char* k : kSensorKeys) {
            const std::string key(k);
            if (key == detected_ch) {
                out.channels[key] = sig;
                out.channel_modes[key] = "real_signal";
            } else {
                out.channels[key] = std::vector<double>(n, 0.0);
                out.channel_modes[key] = "empty";
            }
            if (cfg != nullptr) {
                out.channel_rpms[key] = cfg->get_channel_rpm(key, default_rpm);
            } else {
                const auto& profs = classic_system_profiles();
                auto pit = profs.find(key);
                out.channel_rpms[key] = (pit == profs.end() || pit->second.uses_main_rpm)
                    ? default_rpm
                    : pit->second.nominal_rpm;
            }
        }
        out.rpm = default_rpm;
        out.power_kw = 0.0;
        out.running_hours = 0.0;
        out.engine_room_temp = 35.0;
        out.timestamp = path_to_utf8(path.filename());
        return {std::move(out), fs_real};
    }

    throw std::runtime_error("Неизвестная структура Parquet-файла: " + path.string());
}

X5LoadResult load_x5_measurement(const std::filesystem::path& archive_path, double default_rpm) {
    const std::string upper_name = to_upper_ascii(path_to_utf8(archive_path.filename()));
    const std::string side = (upper_name.find("STBD") != std::string::npos ||
                              upper_name.find("_STB") != std::string::npos ||
                              upper_name.find("STB ") != std::string::npos)
        ? "STBD"
        : "PORT";

    const auto zip_bytes = read_file_bytes(archive_path);
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, zip_bytes.data(), zip_bytes.size(), 0)) {
        throw std::runtime_error("Не удалось открыть архив .x5: " + archive_path.string());
    }

    struct ZipGuard {
        mz_zip_archive* z;
        ~ZipGuard() { mz_zip_reader_end(z); }
    } guard{&zip};

    const mz_uint num_files = mz_zip_reader_get_num_files(&zip);
    std::map<std::string, mz_uint> name_to_index;
    std::vector<std::string> xml_names;
    for (mz_uint i = 0; i < num_files; ++i) {
        char fname[1024]{};
        mz_zip_reader_get_filename(&zip, i, fname, sizeof(fname));
        std::string sname(fname);
        name_to_index[sname] = i;
        const std::string suffix = "procheck_data_signal.xml";
        if (sname.size() >= suffix.size() &&
            sname.compare(sname.size() - suffix.size(), suffix.size(), suffix) == 0) {
            xml_names.push_back(sname);
        }
    }

    struct SensorEntry {
        std::vector<double> sig;
        double fs = 2560.0;
        double rpm = 190.0;
        std::string ts_str;
    };
    std::map<std::string, std::map<int, SensorEntry>> entries_by_ts;

    auto extract_entry_bytes = [&](mz_uint idx) -> std::vector<std::uint8_t> {
        std::size_t sz = 0;
        void* ptr = mz_zip_reader_extract_to_heap(&zip, idx, &sz, 0);
        if (!ptr) return {};
        std::vector<std::uint8_t> buf(static_cast<const std::uint8_t*>(ptr),
                                      static_cast<const std::uint8_t*>(ptr) + sz);
        mz_free(ptr);
        return buf;
    };

    for (const auto& xname : xml_names) {
        const std::string base_bin = xname.substr(0, xname.size() - 4);
        std::string bin_name = base_bin + ".bin";
        if (name_to_index.find(bin_name) == name_to_index.end()) {
            bin_name = base_bin + "_timestamp.bin";
        }
        auto bin_it = name_to_index.find(bin_name);
        if (bin_it == name_to_index.end()) continue;

        const auto raw_bin = extract_entry_bytes(bin_it->second);
        const std::size_t n_floats = raw_bin.size() / sizeof(double);
        if (n_floats < 512) continue;

        std::vector<double> arr_ms2(n_floats);
        for (std::size_t i = 0; i < n_floats; ++i) {
            arr_ms2[i] = read_le<double>(raw_bin.data() + i * sizeof(double)) * kGToMs2;
        }

        const auto xml_bytes = extract_entry_bytes(name_to_index[xname]);
        const std::string xml(reinterpret_cast<const char*>(xml_bytes.data()), xml_bytes.size());

        std::size_t pos = 0;
        while (true) {
            const std::size_t start_tag = xml.find("<tbl_signal_data_element", pos);
            if (start_tag == std::string::npos) break;
            const std::size_t tag_end = xml.find('>', start_tag);
            if (tag_end == std::string::npos) break;

            const std::string open_tag = xml.substr(start_tag, tag_end - start_tag + 1);
            const bool self_closing = (tag_end > start_tag && xml[tag_end - 1] == '/');
            std::size_t body_end = tag_end + 1;
            if (!self_closing) {
                const std::size_t close_tag = xml.find("</tbl_signal_data_element>", tag_end + 1);
                if (close_tag != std::string::npos) {
                    body_end = close_tag;
                    pos = close_tag + 26;
                } else {
                    pos = tag_end + 1;
                }
            } else {
                pos = tag_end + 1;
            }
            const std::string body = xml.substr(tag_end + 1, body_end - (tag_end + 1));

            const std::string sid_str = extract_xml_attr(open_tag, "sensor_id");
            const std::string m_time = extract_xml_attr(open_tag, "measure_time");
            if (sid_str.empty() || m_time.empty()) continue;

            int sid = 0;
            try {
                sid = std::stoi(sid_str);
            } catch (...) {
                continue;
            }
            if (sid < 1 || sid > 4) continue;

            double fs_val = 2560.0;
            const std::string sr_str = extract_xml_attr(open_tag, "sample_rate");
            if (!sr_str.empty()) {
                try { fs_val = std::stod(sr_str); } catch (...) {}
            }

            double rpm_val = 0.0;
            std::size_t bpos = 0;
            while (true) {
                const std::size_t add_s = body.find("<tbl_signal_data_addch_element", bpos);
                if (add_s == std::string::npos) break;
                const std::size_t add_e = body.find('>', add_s);
                if (add_e == std::string::npos) break;
                const std::string add_tag = body.substr(add_s, add_e - add_s + 1);
                if (extract_xml_attr(add_tag, "add_channel_id") == "1") {
                    const std::string avg_s = extract_xml_attr(add_tag, "avg_value");
                    if (!avg_s.empty()) {
                        try { rpm_val = std::stod(avg_s); } catch (...) {}
                    }
                }
                bpos = add_e + 1;
            }

            if (rpm_val <= 0.0) {
                const std::string dreh_s = extract_xml_attr(open_tag, "drehzahl");
                if (!dreh_s.empty()) {
                    try { rpm_val = std::stod(dreh_s) * 60.0; } catch (...) { rpm_val = default_rpm; }
                }
            }
            if (rpm_val <= 0.0) rpm_val = default_rpm;

            std::string ts_key = m_time;
            if (is_numeric_string(m_time)) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.4f", std::stod(m_time));
                ts_key = buf;
            }

            entries_by_ts[ts_key][sid] = SensorEntry{
                arr_ms2,
                fs_val,
                rpm_val,
                excel_date_to_str(m_time)
            };
        }
    }

    if (entries_by_ts.empty()) {
        throw std::runtime_error("В архиве .x5 не найдено подходящих сигналов вибрации: " + archive_path.string());
    }

    // Best group by (num_sensors, valid_rpm 80..300, latest ts_key)
    auto score_of = [](const std::string& ts_k, const std::map<int, SensorEntry>& grp) {
        double sum_r = 0.0;
        for (const auto& [sid, e] : grp) sum_r += e.rpm;
        const double avg_r = sum_r / static_cast<double>(grp.size());
        const int valid_r = (avg_r >= 80.0 && avg_r <= 300.0) ? 1 : 0;
        return std::tuple<std::size_t, int, std::string>(grp.size(), valid_r, ts_k);
    };

    auto best_it = entries_by_ts.begin();
    auto best_score = score_of(best_it->first, best_it->second);
    for (auto it = std::next(entries_by_ts.begin()); it != entries_by_ts.end(); ++it) {
        auto sc = score_of(it->first, it->second);
        if (sc > best_score) {
            best_score = sc;
            best_it = it;
        }
    }

    const auto& best_group = best_it->second;
    std::size_t n_samples = 0;
    double sum_rpm = 0.0;
    for (const auto& [sid, e] : best_group) {
        n_samples = std::max(n_samples, e.sig.size());
        sum_rpm += e.rpm;
    }
    double fs_real = best_group.begin()->second.fs;
    if (fs_real <= 0.0) fs_real = 2560.0;
    const double measured_rpm = sum_rpm / static_cast<double>(best_group.size());
    const std::string ts_str = best_group.begin()->second.ts_str;

    MeasurementFrame out;
    out.time_sec.resize(n_samples);
    for (std::size_t i = 0; i < n_samples; ++i) {
        out.time_sec[i] = static_cast<double>(i) / fs_real;
    }
    const int key_offset = (side == "STBD") ? 4 : 0;
    std::vector<std::string> loaded_keys;

    for (const char* k : kSensorKeys) {
        const std::string key(k);
        out.channels[key] = std::vector<double>(n_samples, 0.0);
        out.channel_modes[key] = "empty";
        out.channel_rpms[key] = (key == "sensor_9") ? 750.0 : measured_rpm;
    }

    for (const auto& [sid, e] : best_group) {
        const std::string target_key = "sensor_" + std::to_string(sid + key_offset);
        auto& dst = out.channels[target_key];
        const std::size_t copy_len = std::min(e.sig.size(), n_samples);
        std::copy_n(e.sig.begin(), copy_len, dst.begin());
        out.channel_modes[target_key] = "real_signal";
        out.channel_rpms[target_key] = e.rpm;
        loaded_keys.push_back(target_key);
    }
    std::sort(loaded_keys.begin(), loaded_keys.end());

    out.rpm = measured_rpm;
    out.power_kw = 18000.0;
    out.running_hours = 0.0;
    out.engine_room_temp = 29.5;
    out.sample_rate_hz = fs_real;
    out.vessel_mode = "azipod_twin";
    out.timestamp = side + " | " + ts_str;

    X5Metadata meta;
    meta.side = side;
    meta.timestamp = ts_str;
    meta.rpm = measured_rpm;
    meta.fs = fs_real;
    meta.n_samples = n_samples;
    meta.loaded_keys = std::move(loaded_keys);

    return {std::move(out), fs_real, std::move(meta)};
}

bool save_svgb_measurement(const std::filesystem::path& path,
                           const MeasurementFrame& frame,
                           const std::string& entry_id,
                           const std::string& label) {
    try {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;

        MeasurementFrame norm = frame;
        norm.ensure_all_channels(nullptr);
        const std::size_t n = norm.time_sec.size();

        std::vector<std::uint8_t> raw_blob;
        nlohmann::json modes_json = nlohmann::json::array();
        nlohmann::json rpms_json = nlohmann::json::array();
        int active_cnt = 0;

        for (const char* k : kSensorKeys) {
            const std::string key(k);
            const std::string& m = norm.channel_modes[key];
            modes_json.push_back(m);
            rpms_json.push_back(norm.channel_rpms[key]);
            if (m != "empty") {
                ++active_cnt;
                const auto& vec = norm.channels[key];
                const std::size_t old_sz = raw_blob.size();
                raw_blob.resize(old_sz + n * sizeof(double));
                std::memcpy(raw_blob.data() + old_sz, vec.data(), n * sizeof(double));
            }
        }
        if (active_cnt == 0 && n > 0) {
            // Ensure at least sensor_1 is stored if all marked empty
            modes_json[0] = "normal";
            const auto& vec = norm.channels["sensor_1"];
            raw_blob.resize(n * sizeof(double));
            std::memcpy(raw_blob.data(), vec.data(), n * sizeof(double));
        }

        const auto comp_blob = zlib_compress_bytes(raw_blob.data(), raw_blob.size());
        const std::uint64_t blob_offset = 20ULL;
        const std::uint64_t index_offset = blob_offset + static_cast<std::uint64_t>(comp_blob.size());

        std::vector<std::uint8_t> hdr;
        hdr.reserve(20);
        hdr.push_back('S'); hdr.push_back('V'); hdr.push_back('G'); hdr.push_back('B');
        append_le<std::uint32_t>(hdr, 1u);
        append_le<std::uint32_t>(hdr, 1u);
        append_le<std::uint64_t>(hdr, index_offset);

        nlohmann::json entry_j = {
            {"id", entry_id.empty() ? "measurement" : entry_id},
            {"label", label.empty() ? (norm.timestamp.empty() ? "Замер" : norm.timestamp) : label},
            {"side", norm.vessel_mode == "azipod_twin" ? "PORT+STBD" : "CLASSIC"},
            {"timestamp", norm.timestamp},
            {"vessel_mode", norm.vessel_mode},
            {"sample_rate_hz", norm.sample_rate_hz},
            {"rpm", norm.rpm},
            {"stbd_rpm", norm.channel_rpms["sensor_5"]},
            {"power_kw", norm.power_kw},
            {"running_hours", norm.running_hours},
            {"engine_room_temp", norm.engine_room_temp},
            {"num_samples", n},
            {"channel_modes", modes_json},
            {"channel_rpms", rpms_json},
            {"blob_offset", blob_offset},
            {"blob_compressed_size", static_cast<std::uint64_t>(comp_blob.size())},
            {"blob_uncompressed_size", static_cast<std::uint64_t>(raw_blob.size())},
        };
        const std::string idx_str = nlohmann::json::array({entry_j}).dump();
        const auto comp_idx = zlib_compress_bytes(reinterpret_cast<const std::uint8_t*>(idx_str.data()), idx_str.size());

        std::vector<std::uint8_t> idx_hdr;
        append_le<std::uint32_t>(idx_hdr, static_cast<std::uint32_t>(comp_idx.size()));
        append_le<std::uint32_t>(idx_hdr, static_cast<std::uint32_t>(idx_str.size()));

        ofs.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
        ofs.write(reinterpret_cast<const char*>(comp_blob.data()), static_cast<std::streamsize>(comp_blob.size()));
        ofs.write(reinterpret_cast<const char*>(idx_hdr.data()), static_cast<std::streamsize>(idx_hdr.size()));
        ofs.write(reinterpret_cast<const char*>(comp_idx.data()), static_cast<std::streamsize>(comp_idx.size()));
        return ofs.good();
    } catch (...) {
        return false;
    }
}

std::vector<SvgbEntryInfo> list_svgb_entries(const std::filesystem::path& path) {
    std::ifstream ifs;
    const auto entries = read_svgb_index_raw(path, ifs);
    std::vector<SvgbEntryInfo> out;
    out.reserve(entries.size());
    for (const auto& e : entries) {
        out.push_back(e.info);
    }
    return out;
}

MeasurementFrame load_svgb_measurement(const std::filesystem::path& path, std::size_t entry_index) {
    std::ifstream ifs;
    const auto entries = read_svgb_index_raw(path, ifs);
    if (entry_index >= entries.size()) {
        throw std::runtime_error("Индекс записи .svgb вне диапазона");
    }
    return decode_svgb_entry_blob(ifs, entries[entry_index]);
}

MeasurementFrame load_svgb_entry(const std::filesystem::path& path, const std::string& entry_id) {
    std::ifstream ifs;
    const auto entries = read_svgb_index_raw(path, ifs);
    for (const auto& e : entries) {
        if (e.info.id == entry_id) {
            return decode_svgb_entry_blob(ifs, e);
        }
    }
    throw std::runtime_error("Запись .svgb не найдена: " + entry_id);
}

bool save_csv_measurement(const std::filesystem::path& path, const MeasurementFrame& frame) {
    try {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;

        MeasurementFrame norm = frame;
        norm.ensure_all_channels(nullptr);
        const std::size_t n = norm.time_sec.size();

        // UTF-8 BOM for Excel compatibility
        ofs << "\xEF\xBB\xBF";
        ofs << "time_sec";
        for (const char* k : kSensorKeys) ofs << ',' << k;
        for (const char* k : kSensorKeys) ofs << ',' << k << "_mode";
        for (const char* k : kSensorKeys) ofs << ',' << k << "_rpm";
        ofs << ",rpm,power_kw,running_hours,engine_room_temp,sample_rate_hz,vessel_mode,timestamp\n";

        const std::string esc_vm = csv_escape(norm.vessel_mode);
        const std::string esc_ts = csv_escape(norm.timestamp);
        char num_buf[64];

        for (std::size_t i = 0; i < n; ++i) {
            std::snprintf(num_buf, sizeof(num_buf), "%.12g", norm.time_sec[i]);
            ofs << num_buf;
            for (const char* k : kSensorKeys) {
                std::snprintf(num_buf, sizeof(num_buf), "%.17g", norm.channels[k][i]);
                ofs << ',' << num_buf;
            }
            for (const char* k : kSensorKeys) {
                ofs << ',' << csv_escape(norm.channel_modes[k]);
            }
            for (const char* k : kSensorKeys) {
                std::snprintf(num_buf, sizeof(num_buf), "%.12g", norm.channel_rpms[k]);
                ofs << ',' << num_buf;
            }
            std::snprintf(num_buf, sizeof(num_buf), "%.12g,%.12g,%.12g,%.12g,%.12g",
                          norm.rpm, norm.power_kw, norm.running_hours,
                          norm.engine_room_temp, norm.sample_rate_hz);
            ofs << ',' << num_buf << ',' << esc_vm << ',' << esc_ts << '\n';
        }
        return ofs.good();
    } catch (...) {
        return false;
    }
}

MeasurementFrame load_csv_measurement(const std::filesystem::path& path,
                                      double default_fs,
                                      double default_rpm,
                                      const HardwareConfig* cfg) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        throw std::runtime_error("Не удалось открыть CSV-файл: " + path.string());
    }
    std::string header_line;
    if (!std::getline(ifs, header_line)) {
        throw std::runtime_error("Пустой CSV-файл: " + path.string());
    }
    if (header_line.size() >= 3 &&
        static_cast<unsigned char>(header_line[0]) == 0xEF &&
        static_cast<unsigned char>(header_line[1]) == 0xBB &&
        static_cast<unsigned char>(header_line[2]) == 0xBF) {
        header_line.erase(0, 3);
    }

    auto headers = parse_csv_line(header_line);
    std::map<std::string, std::size_t> col_idx;
    for (std::size_t i = 0; i < headers.size(); ++i) {
        col_idx[trim_ascii(headers[i])] = i;
    }

    MeasurementFrame out;
    out.sample_rate_hz = default_fs;
    out.rpm = default_rpm;

    const bool has_s1 = col_idx.count("sensor_1") > 0;
    const bool has_sig = col_idx.count("signal") > 0;
    if (!has_s1 && !has_sig) {
        throw std::runtime_error("В CSV отсутствуют колонки sensor_1 или signal");
    }

    std::vector<double> single_sig;
    std::string line;
    bool meta_parsed = false;
    while (std::getline(ifs, line)) {
        if (trim_ascii(line).empty()) continue;
        auto fields = parse_csv_line(line);

        if (has_sig && !has_s1) {
            const std::size_t ci = col_idx["signal"];
            if (ci < fields.size() && !fields[ci].empty()) {
                single_sig.push_back(std::stod(fields[ci]) * kGToMs2);
            }
            continue;
        }

        if (col_idx.count("time_sec") && col_idx["time_sec"] < fields.size()) {
            out.time_sec.push_back(std::stod(fields[col_idx["time_sec"]]));
        }
        for (const char* k : kSensorKeys) {
            const std::string key(k);
            auto it = col_idx.find(key);
            if (it != col_idx.end() && it->second < fields.size() && !fields[it->second].empty()) {
                out.channels[key].push_back(std::stod(fields[it->second]));
            }
        }
        if (!meta_parsed) {
            meta_parsed = true;
            auto get_num = [&](const std::string& col, double& dst) {
                auto it = col_idx.find(col);
                if (it != col_idx.end() && it->second < fields.size() && !fields[it->second].empty()) {
                    dst = std::stod(fields[it->second]);
                }
            };
            auto get_str = [&](const std::string& col, std::string& dst) {
                auto it = col_idx.find(col);
                if (it != col_idx.end() && it->second < fields.size() && !fields[it->second].empty()) {
                    dst = fields[it->second];
                }
            };
            get_num("rpm", out.rpm);
            get_num("power_kw", out.power_kw);
            get_num("running_hours", out.running_hours);
            get_num("engine_room_temp", out.engine_room_temp);
            get_num("sample_rate_hz", out.sample_rate_hz);
            get_str("vessel_mode", out.vessel_mode);
            get_str("timestamp", out.timestamp);
            for (const char* k : kSensorKeys) {
                const std::string key(k);
                std::string mode;
                get_str(key + "_mode", mode);
                if (!mode.empty()) out.channel_modes[key] = mode;
                double crpm = 0.0;
                if (col_idx.count(key + "_rpm") && col_idx[key + "_rpm"] < fields.size() && !fields[col_idx[key + "_rpm"]].empty()) {
                    crpm = std::stod(fields[col_idx[key + "_rpm"]]);
                    out.channel_rpms[key] = crpm;
                }
            }
        }
    }

    if (has_sig && !has_s1) {
        const std::size_t n = single_sig.size();
        const double fs_real = 2560.0;
        out.time_sec.resize(n);
        for (std::size_t i = 0; i < n; ++i) out.time_sec[i] = static_cast<double>(i) / fs_real;
        out.sample_rate_hz = fs_real;
        out.channels["sensor_1"] = std::move(single_sig);
        out.channel_modes["sensor_1"] = "real_signal";
        out.timestamp = path_to_utf8(path.filename());
        out.ensure_all_channels(cfg);
        return out;
    }

    if (out.time_sec.empty() && !out.channels["sensor_1"].empty()) {
        const std::size_t n = out.channels["sensor_1"].size();
        out.time_sec.resize(n);
        for (std::size_t i = 0; i < n; ++i) out.time_sec[i] = static_cast<double>(i) / out.sample_rate_hz;
    } else if (out.time_sec.size() > 2) {
        const double dt = out.time_sec[1] - out.time_sec[0];
        if (dt > 0.0) {
            out.sample_rate_hz = std::round((1.0 / dt) * 100.0) / 100.0;
        }
    }

    out.ensure_all_channels(cfg);
    return out;
}

MeasurementFrame load_any_measurement(const std::filesystem::path& path,
                                      double default_fs,
                                      double default_rpm,
                                      const HardwareConfig* cfg) {
    const std::string ext = to_lower_ascii(path_to_utf8(path.extension()));
    if (ext == ".svgb") {
        return load_svgb_measurement(path, 0);
    }
    if (ext == ".csv") {
        return load_csv_measurement(path, default_fs, default_rpm, cfg);
    }
    if (ext == ".x5") {
        return load_x5_measurement(path, (default_rpm >= 80.0 && default_rpm <= 300.0) ? default_rpm : 190.0).frame;
    }
    if (ext == ".parquet") {
        return load_parquet_measurement(path, default_fs, default_rpm, cfg, true).frame;
    }
    throw std::runtime_error("Неподдерживаемый формат файла: " + ext);
}

std::filesystem::path resolve_runtime_resource(const std::filesystem::path& relative_path) {
    std::error_code ec;
    if (relative_path.is_absolute() && std::filesystem::exists(relative_path, ec)) {
        return relative_path;
    }

#ifdef _WIN32
    wchar_t exe_buf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        const std::filesystem::path exe_dir = std::filesystem::path(exe_buf).parent_path();
        const std::filesystem::path cand1 = exe_dir / relative_path;
        if (std::filesystem::exists(cand1, ec)) return cand1;
        const std::filesystem::path cand2 = exe_dir / ".." / relative_path;
        if (std::filesystem::exists(cand2, ec)) return std::filesystem::weakly_canonical(cand2, ec);
    }
#endif

    const std::filesystem::path cwd_cand = std::filesystem::current_path(ec) / relative_path;
    if (std::filesystem::exists(cwd_cand, ec)) return cwd_cand;
    return {};
}

} // namespace svg
