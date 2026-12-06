/*
 * Copyright (C) 2023 otya <otya281@gmail.com>. All rights reserved.
 *
 * This file is part of libaribcaption.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "renderer/open_type_gsub.hpp"
#include <cstdint>
#include <optional>
#include <vector>

static bool HasBytes(size_t size, size_t offset, size_t count) {
    return offset <= size && count <= size - offset;
}

static bool TryAddOffset(size_t base, size_t delta, size_t limit, size_t& out) {
    if (base > limit || delta > limit - base) {
        return false;
    }
    out = base + delta;
    return true;
}

static bool ReadUint16(const std::vector<uint8_t>& data, size_t offset, uint16_t& out) {
    if (!HasBytes(data.size(), offset, 2)) {
        return false;
    }
    out = static_cast<uint16_t>((static_cast<uint16_t>(data[offset]) << 8) | static_cast<uint16_t>(data[offset + 1]));
    return true;
}

static bool ReadInt16(const std::vector<uint8_t>& data, size_t offset, int16_t& out) {
    uint16_t raw = 0;
    if (!ReadUint16(data, offset, raw)) {
        return false;
    }
    out = static_cast<int16_t>(raw);
    return true;
}

static bool ReadUint32(const std::vector<uint8_t>& data, size_t offset, uint32_t& out) {
    if (!HasBytes(data.size(), offset, 4)) {
        return false;
    }
    out = (static_cast<uint32_t>(data[offset]) << 24) | (static_cast<uint32_t>(data[offset + 1]) << 16) |
          (static_cast<uint32_t>(data[offset + 2]) << 8) | static_cast<uint32_t>(data[offset + 3]);
    return true;
}

static bool ReadOffset16(const std::vector<uint8_t>& data, size_t offset, size_t& out) {
    uint16_t raw = 0;
    if (!ReadUint16(data, offset, raw)) {
        return false;
    }
    out = static_cast<size_t>(raw);
    return true;
}

static bool ReadOffset32(const std::vector<uint8_t>& data, size_t offset, size_t& out) {
    uint32_t raw = 0;
    if (!ReadUint32(data, offset, raw)) {
        return false;
    }
    out = static_cast<size_t>(raw);
    return true;
}

static bool ReadTag(const std::vector<uint8_t>& data, size_t offset, uint32_t& out) {
    if (!HasBytes(data.size(), offset, 4)) {
        return false;
    }
    out = FourCC(data[offset], data[offset + 1], data[offset + 2], data[offset + 3]);
    return true;
}

static auto ReadCoverageTable(const std::vector<uint8_t>& gsub, size_t offset) -> std::optional<std::vector<uint16_t>> {
    uint16_t coverage_format = 0;
    if (!ReadUint16(gsub, offset, coverage_format)) {
        return std::nullopt;
    }
    if (coverage_format == 1) {
        // Coverage Format 1:
        // uint16       coverageFormat
        // uint16       glyphCount
        // uint16       glyphArray[glyphCount]
        uint16_t glyph_count = 0;
        if (!ReadUint16(gsub, offset + 2, glyph_count)) {
            return std::nullopt;
        }
        size_t glyph_array_offset = offset + 4;
        if (!HasBytes(gsub.size(), glyph_array_offset, static_cast<size_t>(glyph_count) * 2)) {
            return std::nullopt;
        }
        std::vector<uint16_t> coverage{};
        coverage.reserve(glyph_count);
        for (size_t coverage_index = 0; coverage_index < glyph_count; coverage_index++) {
            uint16_t glyph_id = 0;
            if (!ReadUint16(gsub, glyph_array_offset + coverage_index * 2, glyph_id)) {
                return std::nullopt;
            }
            coverage.push_back(glyph_id);
        }
        return coverage;
    } else if (coverage_format == 2) {
        // Coverage Format 2:
        // uint16       coverageFormat
        // uint16       rangeCount
        // RangeRecord  rangeRecords[rangeCount]
        //
        // RangeRecord:
        // uint16       startGlyphID
        // uint16       endGlyphID
        // uint16       startCoverageIndex
        uint16_t range_count = 0;
        if (!ReadUint16(gsub, offset + 2, range_count)) {
            return std::nullopt;
        }
        size_t range_records_offset = offset + 4;
        constexpr size_t kRangeRecordSize = 6;
        if (!HasBytes(gsub.size(), range_records_offset, static_cast<size_t>(range_count) * kRangeRecordSize)) {
            return std::nullopt;
        }
        std::vector<uint16_t> coverage{};
        uint32_t coverage_index = 0;
        uint16_t prev_end_glyph_id = 0;
        for (size_t range_index = 0; range_index < range_count; range_index++) {
            size_t record_offset = range_records_offset + range_index * kRangeRecordSize;
            uint16_t start_glyph_id = 0;
            uint16_t end_glyph_id = 0;
            uint16_t start_coverage_index = 0;
            if (!ReadUint16(gsub, record_offset, start_glyph_id) ||
                !ReadUint16(gsub, record_offset + 2, end_glyph_id) ||
                !ReadUint16(gsub, record_offset + 4, start_coverage_index)) {
                return std::nullopt;
            }
            if (start_glyph_id > end_glyph_id || start_coverage_index != coverage_index) {
                return std::nullopt;
            }
            if (range_index > 0 && start_glyph_id <= prev_end_glyph_id) {
                return std::nullopt;
            }
            prev_end_glyph_id = end_glyph_id;
            coverage_index += static_cast<uint32_t>(end_glyph_id) - static_cast<uint32_t>(start_glyph_id) + 1;
            for (uint32_t glyph_id = start_glyph_id; glyph_id <= end_glyph_id; glyph_id++) {
                coverage.push_back(static_cast<uint16_t>(glyph_id));
            }
        }
        return coverage;
    }
    return std::nullopt;
}

static bool ReadScriptFeatureIndices(const std::vector<uint8_t>& gsub,
                                     size_t script_list_offset,
                                     uint32_t required_script_tag,
                                     uint32_t required_lang_sys_tag,
                                     std::vector<uint16_t>& feature_indices) {
    uint16_t script_count = 0;
    if (!ReadUint16(gsub, script_list_offset, script_count)) {
        return false;
    }
    size_t script_records_offset = script_list_offset + 2;
    constexpr size_t kScriptRecordSize = 6;
    if (!HasBytes(gsub.size(), script_records_offset, static_cast<size_t>(script_count) * kScriptRecordSize)) {
        return false;
    }
    // ScriptList table:
    // uint16           scriptCount
    // ScriptRecord     scriptRecords[scriptCount]
    //
    // ScriptRecord:
    // Tag              scriptTag
    // Offset16         scriptOffset
    //
    // Script table:
    // Offset16         defaultLangSysOffset
    // uint16           langSysCount
    // LangSysRecord    langSysRecords[langSysCount]
    //
    // LangSysRecord:
    // Tag              langSysTag
    // Offset16         langSysOffset
    //
    // LangSys table:
    // Offset16 lookupOrderOffset
    // uint16   requiredFeatureIndex
    // uint16   featureIndexCount
    // uint16   featureIndices[featureIndexCount]
    for (size_t script_index = 0; script_index < script_count; script_index++) {
        size_t script_record_offset = script_records_offset + script_index * kScriptRecordSize;
        uint32_t script_tag = 0;
        if (!ReadTag(gsub, script_record_offset, script_tag)) {
            return false;
        }
        if (script_tag != required_script_tag) {
            continue;
        }
        size_t script_rel_offset = 0;
        if (!ReadOffset16(gsub, script_record_offset + 4, script_rel_offset)) {
            return false;
        }
        size_t script_offset = 0;
        if (!TryAddOffset(script_list_offset, script_rel_offset, gsub.size(), script_offset)) {
            return false;
        }
        size_t default_lang_sys_rel_offset = 0;
        uint16_t lang_sys_count = 0;
        if (!ReadOffset16(gsub, script_offset, default_lang_sys_rel_offset) ||
            !ReadUint16(gsub, script_offset + 2, lang_sys_count)) {
            return false;
        }
        size_t lang_sys_records_offset = script_offset + 4;
        constexpr size_t kLangSysRecordSize = 6;
        if (!HasBytes(gsub.size(), lang_sys_records_offset, static_cast<size_t>(lang_sys_count) * kLangSysRecordSize)) {
            return false;
        }
        size_t selected_lang_sys_rel_offset = default_lang_sys_rel_offset;
        for (size_t lang_sys_index = 0; lang_sys_index < lang_sys_count; lang_sys_index++) {
            size_t lang_sys_record_offset = lang_sys_records_offset + lang_sys_index * kLangSysRecordSize;
            uint32_t lang_sys_tag = 0;
            if (!ReadTag(gsub, lang_sys_record_offset, lang_sys_tag)) {
                return false;
            }
            if (lang_sys_tag == required_lang_sys_tag) {
                if (!ReadOffset16(gsub, lang_sys_record_offset + 4, selected_lang_sys_rel_offset)) {
                    return false;
                }
                break;
            }
        }
        if (selected_lang_sys_rel_offset == 0) {
            continue;
        }
        size_t lang_sys_offset = 0;
        if (!TryAddOffset(script_offset, selected_lang_sys_rel_offset, gsub.size(), lang_sys_offset) ||
            !HasBytes(gsub.size(), lang_sys_offset, 6)) {
            return false;
        }
        uint16_t required_feature_index = 0;
        uint16_t feature_index_count = 0;
        if (!ReadUint16(gsub, lang_sys_offset + 2, required_feature_index) ||
            !ReadUint16(gsub, lang_sys_offset + 4, feature_index_count)) {
            return false;
        }
        size_t feature_indices_offset = lang_sys_offset + 6;
        if (!HasBytes(gsub.size(), feature_indices_offset, static_cast<size_t>(feature_index_count) * 2)) {
            return false;
        }
        feature_indices.reserve(static_cast<size_t>(feature_index_count) + (required_feature_index != 0xffff ? 1 : 0));
        if (required_feature_index != 0xffff) {
            feature_indices.push_back(required_feature_index);
        }
        for (size_t i = 0; i < feature_index_count; i++) {
            uint16_t feature_index = 0;
            if (!ReadUint16(gsub, feature_indices_offset + i * 2, feature_index)) {
                return false;
            }
            feature_indices.push_back(feature_index);
        }
        break;
    }
    return true;
}

static bool ParseSingleSubstitutions(const std::vector<uint8_t>& gsub,
                                     uint32_t required_feature_tag,
                                     uint32_t script_tag,
                                     uint32_t lang_sys_tag,
                                     std::unordered_map<uint32_t, uint32_t>& subst_map) {
    size_t gsub_size = gsub.size();
    // GSUB Header:
    // uint16           majorVersion
    // uint16           minorVersion
    // Offset16         scriptListOffset
    // Offset16         featureListOffset
    // Offset16         lookupListOffset
    // Offset32         featureVariationsOffset if majorVersion = 1 and minorVersion = 1
    if (!HasBytes(gsub_size, 0, 10)) {
        return false;
    }
    uint16_t major_version = 0;
    size_t script_list_offset = 0;
    size_t feature_list_offset = 0;
    size_t lookup_list_offset = 0;
    if (!ReadUint16(gsub, 0, major_version) || major_version != 1 || !ReadOffset16(gsub, 4, script_list_offset) ||
        !ReadOffset16(gsub, 6, feature_list_offset) || !ReadOffset16(gsub, 8, lookup_list_offset)) {
        return false;
    }
    if (script_list_offset == 0 || feature_list_offset == 0 || lookup_list_offset == 0) {
        return false;
    }
    std::vector<uint16_t> feature_indices;
    if (!ReadScriptFeatureIndices(gsub, script_list_offset, script_tag, lang_sys_tag, feature_indices)) {
        return false;
    }
    // FeatureList table:
    // uint16           featureCount
    // FeatureRecord    featureRecords[featureCount]
    //
    // FeatureRecord:
    // Tag              featureTag
    // Offset16         featureOffset
    //
    // LookupList table:
    // uint16           lookupCount
    // Offset16         lookupOffsets[lookupCount]
    uint16_t lookup_count = 0;
    if (!ReadUint16(gsub, lookup_list_offset, lookup_count)) {
        return false;
    }
    size_t lookup_offsets_offset = lookup_list_offset + 2;
    if (!HasBytes(gsub_size, lookup_offsets_offset, static_cast<size_t>(lookup_count) * 2)) {
        return false;
    }
    uint16_t feature_count = 0;
    if (!ReadUint16(gsub, feature_list_offset, feature_count)) {
        return false;
    }
    size_t feature_records_offset = feature_list_offset + 2;
    constexpr size_t kFeatureRecordSize = 6;
    if (!HasBytes(gsub_size, feature_records_offset, static_cast<size_t>(feature_count) * kFeatureRecordSize)) {
        return false;
    }
    for (auto feature_index : feature_indices) {
        if (feature_index >= feature_count) {
            return false;
        }
        size_t feature_record_offset = feature_records_offset + static_cast<size_t>(feature_index) * kFeatureRecordSize;
        uint32_t feature_tag = 0;
        if (!ReadTag(gsub, feature_record_offset, feature_tag)) {
            return false;
        }
        if (feature_tag != required_feature_tag) {
            continue;
        }
        size_t feature_rel_offset = 0;
        if (!ReadOffset16(gsub, feature_record_offset + 4, feature_rel_offset)) {
            return false;
        }
        size_t feature_offset = 0;
        if (!TryAddOffset(feature_list_offset, feature_rel_offset, gsub_size, feature_offset)) {
            return false;
        }
        // Feature table:
        // Offset16     featureParamsOffset
        // uint16       lookupIndexCount
        // uint16       lookupListIndices[lookupIndexCount]
        size_t feature_params_offset = 0;
        uint16_t lookup_index_count = 0;
        if (!ReadOffset16(gsub, feature_offset, feature_params_offset) ||
            !ReadUint16(gsub, feature_offset + 2, lookup_index_count)) {
            return false;
        }
        if (feature_params_offset != 0) {
            // FeatureParams tables are defined only for 'cv01'-'cv99', 'size', and 'ss01'-'ss20'.
            return false;
        }
        size_t lookup_list_indices_offset = feature_offset + 4;
        if (!HasBytes(gsub_size, lookup_list_indices_offset, static_cast<size_t>(lookup_index_count) * 2)) {
            return false;
        }
        for (size_t lookup_index = 0; lookup_index < lookup_index_count; lookup_index++) {
            uint16_t lookup_list_index = 0;
            if (!ReadUint16(gsub, lookup_list_indices_offset + lookup_index * 2, lookup_list_index)) {
                return false;
            }
            if (lookup_list_index >= lookup_count) {
                return false;
            }
            size_t lookup_rel_offset = 0;
            if (!ReadOffset16(gsub, lookup_offsets_offset + static_cast<size_t>(lookup_list_index) * 2,
                              lookup_rel_offset)) {
                return false;
            }
            size_t lookup_offset = 0;
            if (!TryAddOffset(lookup_list_offset, lookup_rel_offset, gsub_size, lookup_offset) ||
                !HasBytes(gsub_size, lookup_offset, 6)) {
                return false;
            }
            // Lookup table:
            // uint16           lookupType
            // uint16           lookupFlag
            // uint16           subTableCount
            // Offset16         subtableOffsets[subTableCount]
            // uint16           markFilteringSet if lookupFlag & USE_MARK_FILTERING_SET
            uint16_t lookup_type = 0;
            uint16_t subtable_count = 0;
            if (!ReadUint16(gsub, lookup_offset, lookup_type) || !ReadUint16(gsub, lookup_offset + 4, subtable_count)) {
                return false;
            }
            bool is_extension = lookup_type == 7;
            size_t subtable_offsets_offset = lookup_offset + 6;
            if (!HasBytes(gsub_size, subtable_offsets_offset, static_cast<size_t>(subtable_count) * 2)) {
                return false;
            }
            for (size_t subtable_index = 0; subtable_index < subtable_count; subtable_index++) {
                size_t subtable_rel_offset = 0;
                if (!ReadOffset16(gsub, subtable_offsets_offset + subtable_index * 2, subtable_rel_offset)) {
                    return false;
                }
                size_t subtable_offset = 0;
                if (!TryAddOffset(lookup_offset, subtable_rel_offset, gsub_size, subtable_offset)) {
                    return false;
                }
                uint16_t subst_format = 0;
                if (!ReadUint16(gsub, subtable_offset, subst_format)) {
                    return false;
                }
                uint16_t effective_lookup_type = lookup_type;
                if (is_extension) {
                    // Extension Substitution Subtable Format 1:
                    // uint16       substFormat
                    // uint16       extensionLookupType
                    // Offset32     extensionOffset
                    if (subst_format != 1) {
                        continue;
                    }
                    if (!HasBytes(gsub_size, subtable_offset, 8)) {
                        return false;
                    }
                    uint16_t extension_lookup_type = 0;
                    size_t extension_offset = 0;
                    if (!ReadUint16(gsub, subtable_offset + 2, extension_lookup_type) ||
                        !ReadOffset32(gsub, subtable_offset + 4, extension_offset)) {
                        return false;
                    }
                    effective_lookup_type = extension_lookup_type;
                    if (!TryAddOffset(subtable_offset, extension_offset, gsub_size, subtable_offset) ||
                        !ReadUint16(gsub, subtable_offset, subst_format)) {
                        return false;
                    }
                }
                if (effective_lookup_type == 1) {
                    // LookupType 1: Single Substitution Subtable
                    if (!HasBytes(gsub_size, subtable_offset, 4)) {
                        return false;
                    }
                    size_t coverage_rel_offset = 0;
                    if (!ReadOffset16(gsub, subtable_offset + 2, coverage_rel_offset)) {
                        return false;
                    }
                    size_t coverage_offset = 0;
                    if (!TryAddOffset(subtable_offset, coverage_rel_offset, gsub_size, coverage_offset)) {
                        return false;
                    }
                    auto coverage = ReadCoverageTable(gsub, coverage_offset);
                    if (!coverage) {
                        return false;
                    }
                    if (subst_format == 1) {
                        // Single Substitution Format 1:
                        // uint16   substFormat
                        // Offset16 coverageOffset
                        // int16    deltaGlyphID
                        int16_t delta_glyph_id = 0;
                        if (!ReadInt16(gsub, subtable_offset + 4, delta_glyph_id)) {
                            return false;
                        }
                        for (auto&& glyph_id : coverage.value()) {
                            subst_map[static_cast<uint32_t>(glyph_id)] =
                                static_cast<uint32_t>(static_cast<uint16_t>(glyph_id + delta_glyph_id));
                        }
                    } else if (subst_format == 2) {
                        // Single Substitution Format 2:
                        // uint16   substFormat
                        // Offset16 coverageOffset
                        // uint16   glyphCount
                        // uint16   substituteGlyphIDs[glyphCount]
                        uint16_t glyph_count = 0;
                        if (!ReadUint16(gsub, subtable_offset + 4, glyph_count)) {
                            return false;
                        }
                        size_t substitute_glyph_ids_offset = subtable_offset + 6;
                        if (!HasBytes(gsub_size, substitute_glyph_ids_offset, static_cast<size_t>(glyph_count) * 2) ||
                            glyph_count > coverage->size()) {
                            return false;
                        }
                        for (size_t coverage_index = 0; coverage_index < glyph_count; coverage_index++) {
                            uint16_t substitute_glyph_id = 0;
                            if (!ReadUint16(gsub, substitute_glyph_ids_offset + coverage_index * 2,
                                            substitute_glyph_id)) {
                                return false;
                            }
                            subst_map[static_cast<uint32_t>(coverage.value()[coverage_index])] =
                                static_cast<uint32_t>(substitute_glyph_id);
                        }
                    }
                }
            }
        }
        break;
    }
    return true;
}

auto LoadSingleGSUBTable(const std::vector<uint8_t>& gsub,
                         uint32_t required_feature_tag,
                         uint32_t script_tag,
                         uint32_t lang_sys_tag) -> std::unordered_map<uint32_t, uint32_t> {
    std::unordered_map<uint32_t, uint32_t> subst_map;
    if (!ParseSingleSubstitutions(gsub, required_feature_tag, script_tag, lang_sys_tag, subst_map)) {
        subst_map.clear();
    }
    return subst_map;
}
