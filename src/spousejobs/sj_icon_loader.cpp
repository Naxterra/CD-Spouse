#include "sj_icon_loader.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <unordered_map>

namespace nax::sj {

namespace {

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv.size(), '\0');
    for (size_t i = 0; i < sv.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(sv[i])));
    }
    return out;
}

uint32_t read_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t read_u16_le(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) |
           (static_cast<uint16_t>(p[1]) << 8);
}

bool read_varint(const uint8_t* buf, size_t len, size_t& pos, uint32_t& out_val) noexcept {
    uint32_t val = 0;
    unsigned shift = 0;
    while (pos < len && shift <= 28u) {
        const uint8_t b = buf[pos++];
        val |= static_cast<uint32_t>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0u) {
            out_val = val;
            return true;
        }
        shift += 7u;
    }
    return false;
}

bool parse_trie_strtab(const uint8_t* buf, size_t len, std::unordered_map<uint32_t, std::string>& out) {
    out.clear();
    size_t pos = 0;
    while (pos < len) {
        const uint32_t off = static_cast<uint32_t>(pos);
        uint32_t back = 0;
        uint32_t slen = 0;
        if (!read_varint(buf, len, pos, back) || !read_varint(buf, len, pos, slen)) {
            return false;
        }
        if (slen > len - pos) {
            return false;
        }
        std::string s(reinterpret_cast<const char*>(buf + pos), slen);
        pos += slen;
        if (back == 0u) {
            out.emplace(off, std::move(s));
        } else if (back <= off) {
            const auto it = out.find(off - back);
            if (it != out.end()) {
                out.emplace(off, it->second + s);
            } else {
                out.emplace(off, std::move(s));
            }
        } else {
            out.emplace(off, std::move(s));
        }
    }
    return true;
}

void unpack_rgb565(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) noexcept {
    const uint32_t r5 = (c >> 11) & 0x1Fu;
    const uint32_t g6 = (c >> 5) & 0x3Fu;
    const uint32_t b5 = c & 0x1Fu;
    r = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
    g = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
    b = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
}

void decode_bc1_color_block(
    const uint8_t* blk,
    uint8_t out_rgb[16][4],
    bool allow_punchthrough_alpha) noexcept {
    const uint16_t c0 = read_u16_le(blk);
    const uint16_t c1 = read_u16_le(blk + 2);
    uint8_t pal[4][4]{};
    unpack_rgb565(c0, pal[0][2], pal[0][1], pal[0][0]);
    pal[0][3] = 255u;
    unpack_rgb565(c1, pal[1][2], pal[1][1], pal[1][0]);
    pal[1][3] = 255u;

    if (c0 > c1 || !allow_punchthrough_alpha) {
        for (int ch = 0; ch < 3; ++ch) {
            pal[2][ch] = static_cast<uint8_t>((2u * pal[0][ch] + pal[1][ch] + 1u) / 3u);
            pal[3][ch] = static_cast<uint8_t>((pal[0][ch] + 2u * pal[1][ch] + 1u) / 3u);
        }
        pal[2][3] = 255u;
        pal[3][3] = 255u;
    } else {
        for (int ch = 0; ch < 3; ++ch) {
            pal[2][ch] = static_cast<uint8_t>((pal[0][ch] + pal[1][ch]) / 2u);
            pal[3][ch] = 0u;
        }
        pal[2][3] = 255u;
        pal[3][3] = 0u;
    }

    const uint32_t bits = read_u32_le(blk + 4);
    for (int i = 0; i < 16; ++i) {
        const uint32_t code = (bits >> (2 * i)) & 0x3u;
        out_rgb[i][0] = pal[code][0];
        out_rgb[i][1] = pal[code][1];
        out_rgb[i][2] = pal[code][2];
        out_rgb[i][3] = pal[code][3];
    }
}

void decode_bc3_alpha_block(const uint8_t* blk, uint8_t out_alpha[16]) noexcept {
    const uint8_t a0 = blk[0];
    const uint8_t a1 = blk[1];
    uint8_t lut[8]{};
    lut[0] = a0;
    lut[1] = a1;
    if (a0 > a1) {
        for (int i = 1; i <= 6; ++i) {
            lut[i + 1] = static_cast<uint8_t>(((7 - i) * a0 + i * a1 + 3) / 7);
        }
    } else {
        for (int i = 1; i <= 4; ++i) {
            lut[i + 1] = static_cast<uint8_t>(((5 - i) * a0 + i * a1 + 2) / 5);
        }
        lut[6] = 0u;
        lut[7] = 255u;
    }

    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) {
        bits |= static_cast<uint64_t>(blk[2 + i]) << (8 * i);
    }
    for (int i = 0; i < 16; ++i) {
        out_alpha[i] = lut[(bits >> (3 * i)) & 0x7u];
    }
}

const char* default_category_icon_for_slot(WardrobeSlot slot) noexcept {
    switch (slot) {
        case WardrobeSlot::UpperBody: return "itemicon_abyssreward_animal_consensus_fabric_armor";
        case WardrobeSlot::LowerBody: return "itemicon_abyssreward_eastwitch_fabric_armor";
        case WardrobeSlot::Gloves: return "itemicon_abyssreward_grace_leather_gloves";
        case WardrobeSlot::Boots: return "itemicon_ankle_leather_boots";
        case WardrobeSlot::Helm: return "itemicon_abyssreward_geass_helm";
        case WardrobeSlot::Cloak: return "itemicon_abyssreward_animal_consensus_fabric_cloak";
        case WardrobeSlot::Jacket: return "itemicon_akalinonne_fabric_armor";
        case WardrobeSlot::Vest: return "itemicon_alton_fabric_armor";
        case WardrobeSlot::Shoulder: return "itemicon_abyss_surreal_soldier_platearmor_armor";
        case WardrobeSlot::Belt: return "itemicon_lordofgrassland_belt";
        case WardrobeSlot::Mask: return "itemicon_itemgroup_equip_accessory_mask";
        case WardrobeSlot::Accessory: return "itemicon_accessory_bronze_necklace";
        case WardrobeSlot::Earring: return "itemicon_accessory_folorin_earring";
        case WardrobeSlot::Underwear: return "itemicon_abyssreward_falldeathresistance_fabric_armor";
        case WardrobeSlot::Hair: return "cd_itemicon_barbershop_cd_phw_00_hair_00_0008_01";
        case WardrobeSlot::Count: break;
    }
    return "itemicon_abyssreward_animal_consensus_fabric_armor";
}

} // namespace

bool decode_dds_dxt_to_bgra(
    const uint8_t* data,
    size_t size,
    int& out_width,
    int& out_height,
    std::vector<uint8_t>& out_bgra) {
    out_width = 0;
    out_height = 0;
    out_bgra.clear();
    if (!data || size < 128u || std::memcmp(data, "DDS ", 4) != 0) {
        return false;
    }
    const uint32_t hdr_size = read_u32_le(data + 4);
    const uint32_t height = read_u32_le(data + 12);
    const uint32_t width = read_u32_le(data + 16);
    if (hdr_size != 124u || width == 0u || height == 0u || width > 2048u || height > 2048u) {
        return false;
    }

    const bool is_dxt1 = (std::memcmp(data + 84, "DXT1", 4) == 0);
    const bool is_dxt5 = (std::memcmp(data + 84, "DXT5", 4) == 0);
    if (!is_dxt1 && !is_dxt5) {
        return false;
    }

    const uint32_t bx_cnt = (width + 3u) / 4u;
    const uint32_t by_cnt = (height + 3u) / 4u;
    const size_t block_bytes = is_dxt5 ? 16u : 8u;
    const size_t needed = 128u + static_cast<size_t>(bx_cnt) * static_cast<size_t>(by_cnt) * block_bytes;
    if (size < needed) {
        return false;
    }

    out_bgra.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0u);
    const uint8_t* src = data + 128u;
    for (uint32_t by = 0; by < by_cnt; ++by) {
        for (uint32_t bx = 0; bx < bx_cnt; ++bx) {
            uint8_t px[16][4]{};
            if (is_dxt5) {
                uint8_t alphas[16]{};
                decode_bc3_alpha_block(src, alphas);
                decode_bc1_color_block(src + 8, px, false);
                for (int i = 0; i < 16; ++i) {
                    px[i][3] = alphas[i];
                }
            } else {
                decode_bc1_color_block(src, px, true);
            }
            src += block_bytes;

            for (uint32_t py = 0; py < 4u; ++py) {
                const uint32_t y = by * 4u + py;
                if (y >= height) continue;
                for (uint32_t px_i = 0; px_i < 4u; ++px_i) {
                    const uint32_t x = bx * 4u + px_i;
                    if (x >= width) continue;
                    const size_t dst_off = (static_cast<size_t>(y) * width + x) * 4u;
                    const uint8_t* p = px[py * 4u + px_i];
                    out_bgra[dst_off + 0] = p[0];
                    out_bgra[dst_off + 1] = p[1];
                    out_bgra[dst_off + 2] = p[2];
                    out_bgra[dst_off + 3] = p[3];
                }
            }
        }
    }
    out_width = static_cast<int>(width);
    out_height = static_cast<int>(height);
    return true;
}

bool downsample_bgra_premul(
    const uint8_t* src_bgra,
    int src_w,
    int src_h,
    int dst_size,
    std::vector<uint8_t>& out_bgra) {
    out_bgra.clear();
    if (!src_bgra || src_w <= 0 || src_h <= 0 || src_w > 2048 || src_h > 2048 || dst_size <= 0 || dst_size > 512) {
        return false;
    }
    out_bgra.assign(static_cast<size_t>(dst_size) * static_cast<size_t>(dst_size) * 4u, 0u);
    for (int dy = 0; dy < dst_size; ++dy) {
        const int sy0 = (dy * src_h) / dst_size;
        const int sy1 = std::max(sy0 + 1, ((dy + 1) * src_h) / dst_size);
        for (int dx = 0; dx < dst_size; ++dx) {
            const int sx0 = (dx * src_w) / dst_size;
            const int sx1 = std::max(sx0 + 1, ((dx + 1) * src_w) / dst_size);
            uint64_t sb = 0, sg = 0, sr = 0, sa = 0, cnt = 0;
            for (int sy = sy0; sy < sy1 && sy < src_h; ++sy) {
                for (int sx = sx0; sx < sx1 && sx < src_w; ++sx) {
                    const size_t o = (static_cast<size_t>(sy) * static_cast<size_t>(src_w) + static_cast<size_t>(sx)) * 4u;
                    const uint64_t a = src_bgra[o + 3];
                    sb += src_bgra[o + 0] * a;
                    sg += src_bgra[o + 1] * a;
                    sr += src_bgra[o + 2] * a;
                    sa += a;
                    ++cnt;
                }
            }
            if (cnt == 0u) continue;
            const uint8_t out_a = static_cast<uint8_t>(std::min<uint64_t>(255u, (sa + cnt / 2u) / cnt));
            const uint64_t denom = cnt * 255u;
            const uint8_t out_b = static_cast<uint8_t>(std::min<uint64_t>(out_a, (sb + denom / 2u) / denom));
            const uint8_t out_g = static_cast<uint8_t>(std::min<uint64_t>(out_a, (sg + denom / 2u) / denom));
            const uint8_t out_r = static_cast<uint8_t>(std::min<uint64_t>(out_a, (sr + denom / 2u) / denom));
            const size_t doff = (static_cast<size_t>(dy) * static_cast<size_t>(dst_size) + static_cast<size_t>(dx)) * 4u;
            out_bgra[doff + 0] = out_b;
            out_bgra[doff + 1] = out_g;
            out_bgra[doff + 2] = out_r;
            out_bgra[doff + 3] = out_a;
        }
    }
    return true;
}

bool WardrobeIconArchive::open_from_game_root(const std::wstring& game_root) {
    entries_.clear();
    group_dir_.clear();
    if (game_root.empty()) {
        return false;
    }

    const std::wstring dir = game_root + L"\\0012";
    const std::wstring pamt_path = dir + L"\\0.pamt";

    HANDLE fh = CreateFileW(pamt_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER fsz{};
    if (!GetFileSizeEx(fh, &fsz) || fsz.QuadPart < 32 || fsz.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(fh);
        return false;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(fsz.QuadPart));
    DWORD br = 0;
    const BOOL ok = ReadFile(fh, raw.data(), static_cast<DWORD>(raw.size()), &br, nullptr);
    CloseHandle(fh);
    if (!ok || br != raw.size()) {
        return false;
    }

    const size_t n = raw.size();
    size_t pos = 0;
    if (pos + 12u > n) return false;
    const uint32_t paz_cnt = read_u32_le(raw.data() + 4);
    pos += 12u;

    if (static_cast<uint64_t>(paz_cnt) * 12u > n - pos) return false;
    pos += static_cast<size_t>(paz_cnt) * 12u;

    if (pos + 4u > n) return false;
    const uint32_t fdir_sz = read_u32_le(raw.data() + pos);
    pos += 4u;
    if (fdir_sz > n - pos) return false;
    std::unordered_map<uint32_t, std::string> dirs;
    if (!parse_trie_strtab(raw.data() + pos, fdir_sz, dirs)) return false;
    pos += fdir_sz;

    if (pos + 4u > n) return false;
    const uint32_t fname_sz = read_u32_le(raw.data() + pos);
    pos += 4u;
    if (fname_sz > n - pos) return false;
    std::unordered_map<uint32_t, std::string> names;
    if (!parse_trie_strtab(raw.data() + pos, fname_sz, names)) return false;
    pos += fname_sz;

    if (pos + 4u > n) return false;
    const uint32_t fcnt = read_u32_le(raw.data() + pos);
    pos += 4u;
    if (static_cast<uint64_t>(fcnt) * 16u > n - pos) return false;
    const size_t folder_base = pos;
    pos += static_cast<size_t>(fcnt) * 16u;

    if (pos + 4u > n) return false;
    const uint32_t total_files = read_u32_le(raw.data() + pos);
    pos += 4u;
    if (static_cast<uint64_t>(total_files) * 20u > n - pos) return false;
    const size_t file_base = pos;
    pos += static_cast<size_t>(total_files) * 20u;

    if (pos + 4u > n) return false;
    const uint32_t ext_sz = read_u32_le(raw.data() + pos);
    pos += 4u;
    if (ext_sz > n - pos) return false;

    std::vector<std::string> exts;
    {
        size_t start = pos;
        const size_t end = pos + ext_sz;
        for (size_t i = pos; i <= end; ++i) {
            if (i == end || raw[i] == 0) {
                exts.emplace_back(reinterpret_cast<const char*>(raw.data() + start), i - start);
                start = i + 1;
            }
        }
    }

    for (uint32_t fi = 0; fi < fcnt; ++fi) {
        const uint8_t* fp = raw.data() + folder_base + static_cast<size_t>(fi) * 16u;
        const uint32_t noff = read_u32_le(fp + 4);
        const uint32_t first_file = read_u32_le(fp + 8);
        const uint32_t file_count = read_u32_le(fp + 12);
        const auto dit = dirs.find(noff);
        if (dit == dirs.end()) continue;
        const std::string fl = to_lower_ascii(dit->second);
        if (fl != "ui/texture/icon" && fl != "ui/texture/image/customizeimage") {
            continue;
        }
        if (first_file > total_files || file_count > total_files - first_file) {
            continue;
        }
        for (uint32_t idx = first_file; idx < first_file + file_count; ++idx) {
            const uint8_t* rec = raw.data() + file_base + static_cast<size_t>(idx) * 20u;
            const uint32_t rec_noff = read_u32_le(rec + 0);
            const uint32_t paz_offset = read_u32_le(rec + 4);
            const uint32_t comp_sz = read_u32_le(rec + 8);
            const uint32_t uncomp_sz = read_u32_le(rec + 12);
            const uint16_t paz_id = read_u16_le(rec + 16);
            const uint8_t ext_idx = rec[19];
            if (comp_sz == 0u || comp_sz != uncomp_sz || comp_sz > 2u * 1024u * 1024u) {
                continue;
            }
            if (ext_idx >= exts.size() || to_lower_ascii(exts[ext_idx]) != ".dds") {
                continue;
            }
            const auto nit = names.find(rec_noff);
            if (nit == names.end() || nit->second.empty()) {
                continue;
            }
            entries_.emplace(to_lower_ascii(nit->second), PamtIconEntry{paz_offset, comp_sz, paz_id});
        }
    }

    if (!entries_.empty()) {
        group_dir_ = dir;
        return true;
    }
    return false;
}

bool WardrobeIconArchive::resolve_slot_category_icon(WardrobeSlot slot, std::string& out_icon_key) const {
    const std::string key = default_category_icon_for_slot(slot);
    if (entries_.find(key) != entries_.end()) {
        out_icon_key = key;
        return true;
    }
    return false;
}

bool WardrobeIconArchive::resolve_icon_for_part(
    std::string_view part_name,
    WardrobeSlot slot,
    std::string& out_icon_key,
    bool& out_is_exact) const {
    out_icon_key.clear();
    out_is_exact = false;
    if (entries_.empty()) {
        return false;
    }
    const std::string low = to_lower_ascii(part_name);
    const std::string candidates[] = {
        "itemicon_prefab_" + low,
        "cd_itemicon_barbershop_" + low,
        "cd_itemicon_prefab_" + low,
    };
    for (const auto& cand : candidates) {
        if (entries_.find(cand) != entries_.end()) {
            out_icon_key = cand;
            out_is_exact = true;
            return true;
        }
    }
    return resolve_slot_category_icon(slot, out_icon_key);
}

bool WardrobeIconArchive::decode_icon_bgra32(
    std::string_view icon_key,
    int target_size,
    std::vector<uint8_t>& out_bgra) const {
    out_bgra.clear();
    if (group_dir_.empty() || entries_.empty() || target_size <= 0) {
        return false;
    }
    const auto it = entries_.find(to_lower_ascii(icon_key));
    if (it == entries_.end()) {
        return false;
    }
    const PamtIconEntry& e = it->second;
    const std::wstring paz_path = group_dir_ + L"\\" + std::to_wstring(e.paz_id) + L".paz";

    HANDLE fh = CreateFileW(paz_path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER off{};
    off.QuadPart = static_cast<LONGLONG>(e.paz_offset);
    if (!SetFilePointerEx(fh, off, nullptr, FILE_BEGIN)) {
        CloseHandle(fh);
        return false;
    }
    std::vector<uint8_t> dds(e.size);
    DWORD br = 0;
    const BOOL ok = ReadFile(fh, dds.data(), e.size, &br, nullptr);
    CloseHandle(fh);
    if (!ok || br != e.size) {
        return false;
    }

    int w = 0, h = 0;
    std::vector<uint8_t> full_bgra;
    if (!decode_dds_dxt_to_bgra(dds.data(), dds.size(), w, h, full_bgra)) {
        return false;
    }
    return downsample_bgra_premul(full_bgra.data(), w, h, target_size, out_bgra);
}

} // namespace nax::sj
