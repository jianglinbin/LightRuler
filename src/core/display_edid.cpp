#include "core/display_edid.h"

#include <cstring>
#include <sstream>

namespace lr {
namespace {

// EDID 1.x 固定头：00 FF FF FF FF FF FF 00
constexpr uint8_t kEdidHeader[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

wchar_t ToPnpLetter(uint8_t v) {
    return v == 0 ? L'?' : static_cast<wchar_t>(L'A' + v - 1);
}

// 描述符文本位于第 5~17 字节，ASCII，以 0x0A（换行）或空格终止
std::wstring DescriptorString(const uint8_t* p) {
    std::wstring s;
    for (int i = 5; i < 18; ++i) {
        const uint8_t c = p[i];
        if (c == 0x0A || c == 0x00) break;
        s.push_back(static_cast<wchar_t>(c));
    }
    return s;
}

}  // namespace

bool ParseEdid(const uint8_t* data, size_t size, EdidInfo& out) {
    out = EdidInfo{};
    if (data == nullptr || size < 128) return false;
    if (std::memcmp(data, kEdidHeader, sizeof(kEdidHeader)) != 0) return false;  // 固定头

    // 校验和：前 128 字节按字节累加必须为 0（模 256）
    uint8_t checksum = 0;
    for (size_t i = 0; i < 128; ++i) {
        checksum = static_cast<uint8_t>(checksum + data[i]);
    }
    if (checksum != 0) return false;

    out.manufacturer.assign({
        ToPnpLetter(static_cast<uint8_t>((data[8] >> 2) & 0x1F)),
        ToPnpLetter(static_cast<uint8_t>(((data[8] & 0x03) << 3) | ((data[9] >> 5) & 0x1F))),
        ToPnpLetter(static_cast<uint8_t>(data[9] & 0x1F)),
    });
    out.product_code = static_cast<uint16_t>(data[10] | (static_cast<uint16_t>(data[11]) << 8));
    out.serial_number = static_cast<uint32_t>(data[12]) |
                        (static_cast<uint32_t>(data[13]) << 8) |
                        (static_cast<uint32_t>(data[14]) << 16) |
                        (static_cast<uint32_t>(data[15]) << 24);
    out.production_week = data[16];
    out.production_year = 1990 + data[17];
    out.width_cm = data[21];
    out.height_cm = data[22];

    // 4 个描述符块：偏移 54/72/90/108，各 18 字节
    for (int base = 54; base <= 108; base += 18) {
        const uint8_t* p = data + base;
        if (p[0] != 0 || p[1] != 0 || p[2] != 0) continue;  // 非文本描述符
        if (p[3] == 0xFC) {
            out.monitor_name = DescriptorString(p);
        } else if (p[3] == 0xFF) {
            out.serial_string = DescriptorString(p);
        }
    }

    std::wstringstream fp;
    fp << out.manufacturer << L'-' << out.product_code << L'-';
    // 优先描述符序列号字符串（部分厂商如 ASUS 在序列号字段填 0x01010101 占位值），
    // 为空时退化为序列号数字字段；两者皆无则仅到产品码（上层附加 UID 去重）
    if (!out.serial_string.empty()) {
        fp << out.serial_string;
    } else if (out.serial_number != 0) {
        fp << out.serial_number;
    }
    out.fingerprint = fp.str();
    return true;
}

}  // namespace lr
