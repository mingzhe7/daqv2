#ifndef CMDPACKER_H
#define CMDPACKER_H

#include <vector>
#include <cstdint>
#include <string>
#include <stdexcept> // 包含异常类的定义

// --- 辅助函数声明 ---
// 这些函数因为短小且频繁调用，可以保留在头文件中并声明为 inline，
// 这样有助于编译器优化，同时避免多重定义问题。
inline void append_uint16_be(std::vector<uint8_t>& vec, uint16_t val) {
    vec.push_back(static_cast<uint8_t>((val >> 8) & 0xFF));
    vec.push_back(static_cast<uint8_t>(val & 0xFF));
}

inline void append_uint24_be(std::vector<uint8_t>& vec, uint32_t val) {
    vec.push_back(static_cast<uint8_t>((val >> 16) & 0xFF));
    vec.push_back(static_cast<uint8_t>((val >> 8) & 0xFF));
    vec.push_back(static_cast<uint8_t>(val & 0xFF));
}

inline void append_uint32_be(std::vector<uint8_t>& vec, uint32_t val) {
    vec.push_back(static_cast<uint8_t>((val >> 24) & 0xFF));
    vec.push_back(static_cast<uint8_t>((val >> 16) & 0xFF));
    vec.push_back(static_cast<uint8_t>((val >> 8) & 0xFF));
    vec.push_back(static_cast<uint8_t>(val & 0xFF));
}


/**
 * @brief 命令基类
 */
class Command {
public:
    virtual ~Command() = default;
    virtual std::vector<uint8_t> pack() const = 0;

protected:
    uint32_t calculate_bcc_placeholder(const std::vector<uint8_t>& data_for_bcc) const;
};


/**
 * @brief TPX4配置命令
 */
class TPX4ConfigCommand : public Command {
public:
    TPX4ConfigCommand();

    void update(uint16_t reg_address, const std::vector<uint8_t>& payload,
                uint16_t tpx4_id, uint8_t sync_header,
                uint16_t chip_id, bool rw_flag);

    std::vector<uint8_t> pack() const override;

private:
    uint16_t register_address_;
    std::vector<uint8_t> original_payload_;
    std::vector<uint8_t> padded_payload_;
    
    uint16_t tpx4_id_val_;
    uint8_t  sync_header_val_;
    uint16_t chip_id_val_;
    bool     read_write_flag_val_;

    bool initialized_;
};


/**
 * @brief 寄存器配置命令
 */
class RegisterConfigCommand : public Command {
public:
    RegisterConfigCommand();

    void update(uint16_t reg_address, uint32_t cmd_data, uint16_t write_read);

    std::vector<uint8_t> pack() const override;

private:
    uint16_t register_address_;
    uint32_t data_payload_;
    uint16_t write_read_val_;
    bool initialized_;
};


/**
 * @brief 时钟芯片配置命令
 */
class ClockChipConfigCommand : public Command {
public:
    ClockChipConfigCommand();

    void update(uint16_t reg_address, uint8_t config_param);

    std::vector<uint8_t> pack() const override;

private:
    uint16_t register_address_;
    uint8_t  data_payload_;
    bool initialized_;
};

#endif // CMDPACKER_H