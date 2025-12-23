#include "cmdPacker.h" // 包含对应的头文件
#include <numeric>     // 用于占位符 BCC 计算
#include <algorithm>   // 用于 std::copy
#include <iomanip>    // 用于 std::setw 和 std::setfill
#include <iostream>    // 用于 std::cout
// --- Command 基类方法实现 ---

uint32_t Command::calculate_bcc_placeholder(const std::vector<uint8_t>& data_for_bcc) const {
    if (data_for_bcc.empty()) {
        return 0;
    }
    uint32_t bcc = 0;
    for (uint8_t byte : data_for_bcc) {
        bcc += byte;
    }
    return bcc;
}


// --- TPX4ConfigCommand 类方法实现 ---

TPX4ConfigCommand::TPX4ConfigCommand()
    : register_address_(0),
      tpx4_id_val_(0x0001),
      sync_header_val_(0xA2),
      chip_id_val_(0),
      read_write_flag_val_(false),
      initialized_(false) {}

void TPX4ConfigCommand::update(uint16_t reg_address, const std::vector<uint8_t>& payload,
                               uint16_t tpx4_id, uint8_t sync_header,
                               uint16_t chip_id, bool rw_flag) {
    register_address_ = reg_address;
    original_payload_ = payload;
    tpx4_id_val_ = tpx4_id;
    sync_header_val_ = sync_header;

    if (chip_id > 0x7FFF) { // chip_id 是15位
        initialized_ = false;
        throw std::invalid_argument("TPX4ConfigCommand: chip_id 必须是15位有效值 (0-32767)。");
    }
    chip_id_val_ = chip_id;
    read_write_flag_val_ = rw_flag;

    size_t payload_size_bytes = original_payload_.size();
    if (payload_size_bytes != 2 && payload_size_bytes != 4 &&
        payload_size_bytes != 32 && payload_size_bytes != 48 &&
        payload_size_bytes != 512) {
        initialized_ = false;
        throw std::invalid_argument("TPX4ConfigCommand: 无效的payload大小。有效字节数必须是 2, 4, 32, 48, 或 512。");
    }

    padded_payload_ = original_payload_;
    size_t remainder = padded_payload_.size() % 4;
    if (remainder != 0) {
        padded_payload_.resize(padded_payload_.size() + (4 - remainder), 0);
    }
    initialized_ = true;
}
std::vector<uint8_t> TPX4ConfigCommand::pack() const {
    if (!initialized_) {
        throw std::runtime_error("TPX4ConfigCommand: 对象未初始化。请在调用 pack() 前先调用 update()。");
    }

    std::vector<uint8_t> packed_command;
    std::vector<uint8_t> data_for_bcc;

    // --- 数据准备 ---
    uint32_t packet_header = 0xaabbccdd;
    uint32_t cmd_num_calc_bits = 8 + 15 + 1 + 16 + 24 + (padded_payload_.size() * 8);
    uint16_t cmd_num_val = static_cast<uint16_t>(cmd_num_calc_bits / 32);
    uint16_t chip_id_rw_combined = (chip_id_val_ << 1) | (read_write_flag_val_ ? 1 : 0);
    uint32_t payload_count_bytes = static_cast<uint32_t>(original_payload_.size());
    uint32_t packet_trailer = 0xccddeeff;

    // --- 打包 ---
    append_uint32_be(packed_command, packet_header);
    append_uint16_be(data_for_bcc, tpx4_id_val_);
    append_uint16_be(data_for_bcc, cmd_num_val);
    data_for_bcc.push_back(sync_header_val_);
    append_uint16_be(data_for_bcc, chip_id_rw_combined);
    append_uint16_be(data_for_bcc, register_address_);
    append_uint24_be(data_for_bcc, payload_count_bytes);
    data_for_bcc.insert(data_for_bcc.end(), padded_payload_.begin(), padded_payload_.end());
    packed_command.insert(packed_command.end(), data_for_bcc.begin(), data_for_bcc.end());
    uint32_t bcc = calculate_bcc_placeholder(data_for_bcc);
    append_uint32_be(packed_command, bcc);
    append_uint32_be(packed_command, packet_trailer);

    // ====================== 开始打印所有字段的详细信息 [修正] ======================
    // std::cout << "\n--- TPX4ConfigCommand::pack() 字段详情 ---\n";
    // // *** 修正点：在所有打印前设置好十六进制和填充符 ***
    // std::cout << std::hex << std::setfill('0');

    // std::cout << "输入参数:\n";
    // std::cout << "  - TPX4 ID          : 0x" << std::setw(4) << tpx4_id_val_ << "\n";
    // std::cout << "  - Sync Header      : 0x" << std::setw(2) << static_cast<int>(sync_header_val_) << "\n";
    // std::cout << "  - Chip ID          : 0x" << std::setw(4) << chip_id_val_ << " (15位)\n";
    // std::cout << "  - R/W Flag         : " << (read_write_flag_val_ ? "1 (写)" : "0 (读)") << "\n";
    // std::cout << "  - Register Address : 0x" << std::setw(4) << register_address_ << "\n";
    // // *** 修正点：在打印大小后，立即切回十六进制，再进行循环 ***
    // std::cout << "  - Original Payload (" << std::dec << original_payload_.size() << " 字节): 0x " << std::hex;
    for(const auto& byte : original_payload_) {
        std::cout << std::setw(2) << static_cast<int>(byte) << " ";
    }
    std::cout << "\n\n";

    // std::cout << "数据包结构 (大端序):\n";
    // std::cout << "  [1] 数据包头 (4字节) : 0x" << std::setw(8) << packet_header << "\n";
    // std::cout << "  --- 用于BCC计算的数据块 (共 " << std::dec << data_for_bcc.size() << " 字节) ---\n" << std::hex;
    // std::cout << "  [2] TPX4 ID (2字节)    : 0x" << std::setw(4) << tpx4_id_val_ << "\n";
    // std::cout << "  [3] 命令字长度 (2字节) : 0x" << std::setw(4) << cmd_num_val << " (由 " << std::dec << cmd_num_calc_bits << " 位计算得)\n" << std::hex;
    // std::cout << "  [4] 同步头 (1字节)     : 0x" << std::setw(2) << static_cast<int>(sync_header_val_) << "\n";
    // std::cout << "  [5] 组合值 (2字节)     : 0x" << std::setw(4) << chip_id_rw_combined << " (Chip ID + R/W Flag)\n";
    // std::cout << "  [6] 寄存器地址 (2字节) : 0x" << std::setw(4) << register_address_ << "\n";
    // std::cout << "  [7] 载荷字节数 (3字节) : 0x" << std::setw(6) << payload_count_bytes << " (值为 " << std::dec << payload_count_bytes << ")\n" << std::hex;
    // // *** 修正点：同上，确保循环前是十六进制模式 ***
    // std::cout << "  [8] 填充后载荷 (" << std::dec << padded_payload_.size() << "字节) : 0x " << std::hex;
    // for(const auto& byte : padded_payload_) {
    //     std::cout << std::setw(2) << static_cast<int>(byte) << " ";
    // }
    // std::cout << "\n";
    // std::cout << "  -----------------------------------------\n";
    // std::cout << "  [9] BCC校验和 (4字节)  : 0x" << std::setw(8) << bcc << "\n";
    // std::cout << "  [10] 数据包尾 (4字节)  : 0x" << std::setw(8) << packet_trailer << "\n\n";

    // // *** 修正点：确保最终数据包打印前是十六进制模式 ***
    // std::cout << "最终生成的完整数据包 (共 " << std::dec << packed_command.size() << " 字节):\n0x " << std::hex;
    for (const auto& byte : packed_command) {
        std::cout << std::setw(2) << static_cast<int>(byte) << " ";
    }
   // std::cout << std::dec << "\n------------------------------------------\n" << std::endl;
    // ====================== 打印结束 ======================

    return packed_command;
}
// std::vector<uint8_t> TPX4ConfigCommand::pack() const {
//     if (!initialized_) {
//         throw std::runtime_error("TPX4ConfigCommand: 对象未初始化。请在调用 pack() 前先调用 update()。");
//     }

//     std::vector<uint8_t> packed_command;
//     std::vector<uint8_t> data_for_bcc;

//     append_uint32_be(packed_command, 0xaabbccdd);
//     append_uint16_be(data_for_bcc, tpx4_id_val_);
//     uint32_t cmd_num_calc_bits = 8 + 15 + 1 + 16 + 24 + (padded_payload_.size() * 8);
//     uint16_t cmd_num_val = static_cast<uint16_t>(cmd_num_calc_bits / 32);
//     append_uint16_be(data_for_bcc, cmd_num_val);
//     data_for_bcc.push_back(sync_header_val_);
//     uint16_t chip_id_rw_combined = (chip_id_val_ << 1) | (read_write_flag_val_ ? 1 : 0);
//     append_uint16_be(data_for_bcc, chip_id_rw_combined);
//     append_uint16_be(data_for_bcc, register_address_);
//     uint32_t payload_count_bytes = static_cast<uint32_t>(original_payload_.size());
//     append_uint24_be(data_for_bcc, payload_count_bytes);
//     data_for_bcc.insert(data_for_bcc.end(), padded_payload_.begin(), padded_payload_.end());
//     packed_command.insert(packed_command.end(), data_for_bcc.begin(), data_for_bcc.end());
//     uint32_t bcc = calculate_bcc_placeholder(data_for_bcc);
//     append_uint32_be(packed_command, bcc);
//     append_uint32_be(packed_command, 0xccddeeff);
    
//     return packed_command;
// }


// --- RegisterConfigCommand 类方法实现 ---

RegisterConfigCommand::RegisterConfigCommand() 
    : register_address_(0),
      data_payload_(0),
      write_read_val_(0x0000),
      initialized_(false) {}

void RegisterConfigCommand::update(uint16_t reg_address, uint32_t cmd_data, uint16_t write_read) {
    register_address_ = reg_address;
    data_payload_ = cmd_data;

    if (write_read != 0x0000 && write_read != 0x0001) {
        initialized_ = false;
        throw std::invalid_argument("RegisterConfigCommand: Write/Read 标志必须是 0x0000 (写) 或 0x0001 (读)。");
    }
    write_read_val_ = write_read;
    initialized_ = true;
}

std::vector<uint8_t> RegisterConfigCommand::pack() const {
    if (!initialized_) {
        throw std::runtime_error("RegisterConfigCommand: 对象未初始化。请在调用 pack() 前先调用 update()。");
    }

    std::vector<uint8_t> packed_command;
    std::vector<uint8_t> data_for_bcc;

    append_uint32_be(packed_command, 0x11223344);
    uint32_t cmd_num_calc_bits = 16 + 16 + 32;
    uint32_t cmd_num_val = cmd_num_calc_bits / 32;
    append_uint32_be(data_for_bcc, cmd_num_val & 0x0000FFFF);
    append_uint16_be(data_for_bcc, write_read_val_);
    append_uint16_be(data_for_bcc, register_address_);
    append_uint32_be(data_for_bcc, data_payload_);
    packed_command.insert(packed_command.end(), data_for_bcc.begin(), data_for_bcc.end());
    uint32_t bcc = calculate_bcc_placeholder(data_for_bcc);
    append_uint32_be(packed_command, bcc);
    append_uint32_be(packed_command, 0xccddeeff);
    
    return packed_command;
}


// --- ClockChipConfigCommand 类方法实现 ---

ClockChipConfigCommand::ClockChipConfigCommand()
    : register_address_(0), data_payload_(0), initialized_(false) {}

void ClockChipConfigCommand::update(uint16_t reg_address, uint8_t config_param) {
    register_address_ = reg_address;
    data_payload_ = config_param;
    initialized_ = true;
}

std::vector<uint8_t> ClockChipConfigCommand::pack() const {
    if (!initialized_) {
        throw std::runtime_error("ClockChipConfigCommand: 对象未初始化。请在调用 pack() 前先调用 update()。");
    }

    std::vector<uint8_t> packed_command;
    std::vector<uint8_t> data_for_bcc;

    append_uint32_be(packed_command, 0xa0a0a0a0);
    uint32_t cmd_num_calc_bits = 8 + 16 + 8;
    uint32_t cmd_num_val = cmd_num_calc_bits / 32;
    append_uint32_be(data_for_bcc, cmd_num_val & 0x0000FFFF);
    data_for_bcc.push_back(0x00);
    append_uint16_be(data_for_bcc, register_address_);
    data_for_bcc.push_back(data_payload_);
    packed_command.insert(packed_command.end(), data_for_bcc.begin(), data_for_bcc.end());
    uint32_t bcc = calculate_bcc_placeholder(data_for_bcc);
    append_uint32_be(packed_command, bcc);
    append_uint32_be(packed_command, 0xccddeeff);
    
    return packed_command;
}