#include "rom_id.hpp"

#include <algorithm>
#include <fstream>
#include <utility>

#ifdef _WIN32
#   ifndef WIN32_LEAN_AND_MEAN
#       define WIN32_LEAN_AND_MEAN
#   endif
#   include <Windows.h>
#   include <bcrypt.h>
#endif

namespace tgo {

RomByteOrder detect_byte_order(const std::vector<uint8_t>& rom) {
    if (rom.size() < 4) {
        return RomByteOrder::Unknown;
    }
    const uint32_t w = (uint32_t(rom[0]) << 24) | (uint32_t(rom[1]) << 16) | (uint32_t(rom[2]) << 8) | rom[3];
    switch (w) {
        case 0x80371240: return RomByteOrder::BigEndian;
        case 0x37804012: return RomByteOrder::ByteSwapped;
        case 0x40123780: return RomByteOrder::LittleEndian;
        default:         return RomByteOrder::Unknown;
    }
}

bool normalize_to_z64(std::vector<uint8_t>& rom) {
    const RomByteOrder order = detect_byte_order(rom);
    switch (order) {
        case RomByteOrder::BigEndian:
            return true;
        case RomByteOrder::ByteSwapped:
            for (size_t i = 0; i + 1 < rom.size(); i += 2) {
                std::swap(rom[i], rom[i + 1]);
            }
            return true;
        case RomByteOrder::LittleEndian:
            for (size_t i = 0; i + 3 < rom.size(); i += 4) {
                std::swap(rom[i], rom[i + 3]);
                std::swap(rom[i + 1], rom[i + 2]);
            }
            return true;
        default:
            return false;
    }
}

std::optional<std::string> sha1_hex(const std::vector<uint8_t>& data) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    uint8_t digest[20]{};
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, 0));
    ok = ok && BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0));
    // BCryptHashData prend une longueur ULONG : on hache par blocs.
    for (size_t off = 0; ok && off < data.size();) {
        const ULONG chunk = static_cast<ULONG>(std::min<size_t>(data.size() - off, 1u << 30));
        ok = BCRYPT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(data.data() + off), chunk, 0));
        off += chunk;
    }
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) {
        return std::nullopt;
    }
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(40);
    for (uint8_t b : digest) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0xF]);
    }
    return out;
#else
    (void)data;
    return std::nullopt;
#endif
}

std::vector<uint8_t> read_whole_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) {
        return {};
    }
    const std::streamsize size = f.tellg();
    std::vector<uint8_t> out(static_cast<size_t>(size));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(out.data()), size)) {
        return {};
    }
    return out;
}

} // namespace tgo
