#pragma once

#include <cstdint>
#include <string>

namespace lr {

// EDID 基础块（128 字节）解析结果
struct EdidInfo {
    std::wstring manufacturer;    // PNP 厂商三字母，如 DEL
    uint16_t product_code = 0;
    uint32_t serial_number = 0;
    std::wstring serial_string;   // 描述符 0xFF 中的序列号字符串（可能为空）
    std::wstring monitor_name;    // 描述符 0xFC 中的型号名（可能为空）
    uint32_t width_cm = 0;
    uint32_t height_cm = 0;
    int production_week = -1;
    int production_year = -1;

    // 指纹规则（MVP_PLAN 约束：按显示器指纹匹配配置）：
    //   描述符序列号字符串存在 -> 厂商-产品码-字符串序列号（部分厂商序列号字段是占位值）
    //   否则有序列号字段       -> 厂商-产品码-序列号（十进制）
    //   都没有                 -> 厂商-产品码（由上层附加设备实例 UID 去重）
    std::wstring fingerprint;
};

// 解析 EDID。数据缺失、版本不符或校验和不通过返回 false；成功时填充 out（含指纹）。
bool ParseEdid(const uint8_t* data, size_t size, EdidInfo& out);

}  // namespace lr
