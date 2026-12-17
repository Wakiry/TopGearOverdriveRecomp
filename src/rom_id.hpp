// Identification de la ROM fournie par l'utilisateur.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tgo {

enum class RomByteOrder { BigEndian /* .z64 */, ByteSwapped /* .v64 */, LittleEndian /* .n64 */, Unknown };

// Detecte l'ordre des octets a partir des 4 premiers octets (0x80371240 en .z64).
RomByteOrder detect_byte_order(const std::vector<uint8_t>& rom);

// Convertit la ROM en .z64 (big-endian) en place. Renvoie false si format inconnu.
bool normalize_to_z64(std::vector<uint8_t>& rom);

// SHA-1 en hexadecimal minuscule (API BCrypt de Windows), ou nullopt en cas d'echec.
std::optional<std::string> sha1_hex(const std::vector<uint8_t>& data);

std::vector<uint8_t> read_whole_file(const std::filesystem::path& path);

} // namespace tgo
