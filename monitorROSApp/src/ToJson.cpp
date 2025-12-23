#include "ToJson.h" // 
#include <iostream>      // 用于 std::cout, std::cerr

// 构造函数实现
ToJson::ToJson(const std::string& output_filename) //  
    : output_filename_(output_filename), index_counter_(1), first_entry_(true) {
    // 初始化成员变量
}

// 析构函数实现
ToJson::~ToJson() { //  
    if (outfile_.is_open()) {
        outfile_.close();
    }
}

// 主处理函数实现
bool ToJson::process_files(const std::vector<std::string>& input_filenames) { //  
    outfile_.open(output_filename_);
    if (!outfile_.is_open()) {
        std::cerr << "错误：无法创建或打开输出文件 '" << output_filename_ << "'。" << std::endl;
        return false;
    }

    index_counter_ = 1;
    first_entry_ = true;

    write_json_header();

    for (const std::string& current_input_filename : input_filenames) {
        process_single_file(current_input_filename);
    }

    write_json_footer();

    if (outfile_.is_open()) {
        outfile_.close();
    }
    return true;
}

// 辅助方法：去除字符串首尾空白
std::string ToJson::trim(const std::string& str) const { //  
    const std::string WHITESPACE = " \n\r\t\f\v";
    size_t start = str.find_first_not_of(WHITESPACE);
    if (start == std::string::npos) {
        return "";
    }
    size_t end = str.find_last_not_of(WHITESPACE);
    return str.substr(start, (end - start + 1));
}

// 辅助方法：检查字符是否为十六进制数字
bool ToJson::is_hex_char(char c) const { //  
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

// 辅助方法：验证十六进制负载
bool ToJson::is_valid_hex_payload(const std::string& payload, size_t expected_length) const { //  
    if (payload.length() != expected_length) {
        return false;
    }
    for (char c : payload) {
        if (!is_hex_char(c)) {
            return false;
        }
    }
    return true;
}

// 核心逻辑：处理单个输入文件
void ToJson::process_single_file(const std::string& input_filename) { //  
    std::ifstream infile(input_filename);
    if (!infile.is_open()) {
        std::cerr << "警告：无法打开输入文件 '" << input_filename << "'。将跳过此文件。" << std::endl;
        return;
    }

    std::cout << "正在处理文件: " << input_filename << "..." << std::endl;
    std::string line;
    while (std::getline(infile, line)) {
        std::string trimmed_line = trim(line);

        if (trimmed_line.empty()) {
            continue;
        }

        if (trimmed_line.rfind("0x", 0) == 0 && trimmed_line.length() == 8) {
            std::string hex_payload = trimmed_line.substr(2);
            if (is_valid_hex_payload(hex_payload, 6)) {
                std::string address_hex = hex_payload.substr(0, 4);
                std::string data_hex = hex_payload.substr(4, 2);
                write_json_entry(address_hex, data_hex);
                continue;
            }
        }

        if (trimmed_line.rfind("//", 0) == 0) {
            continue;
        }
        if (trimmed_line.rfind("/*", 0) == 0 &&
            (trimmed_line.length() >= 4 && trimmed_line.rfind("*/", trimmed_line.length() - 2) != std::string::npos)) {
            continue;
        }
        
        std::cerr << "警告：在文件 '" << input_filename << "' 中发现无法识别或格式错误的行，已跳过: \"" << trimmed_line << "\"" << std::endl;
    }
    infile.close();
    std::cout << "文件 '" << input_filename << "' 处理完毕。" << std::endl;
}

// JSON写入辅助方法实现
void ToJson::write_json_header() { //  
    if (outfile_.is_open()) {
        outfile_ << "{\n";
        outfile_ << "    \"cata\": \"CLK\",\n";
        outfile_ << "    \"Init\": {\n";
    }
}

void ToJson::write_json_footer() { //  
    if (outfile_.is_open()) {
        outfile_ << "\n    }\n";
        outfile_ << "}\n";
    }
}

void ToJson::write_json_entry(const std::string& address_hex, const std::string& data_hex) { //  
    if (!outfile_.is_open()) return;

    if (!first_entry_) {
        outfile_ << ",\n";
    }
    first_entry_ = false;

    outfile_ << "        \"index" << index_counter_++ << "\": {\n";
    outfile_ << "            \"address\": \"0x" << address_hex << "\",\n";
    outfile_ << "            \"data\": \"0x" << data_hex << "\"\n";
    outfile_ << "        }";
}
