#ifndef TO_JSON_H
#define TO_JSON_H

#include <string>   // 用于 std::string
#include <vector>   // 用于 std::vector
#include <fstream>  // 用于 std::ofstream (作为成员变量) 和 std::ifstream (在私有方法中使用)

class ToJson { // 
public:
    // 构造函数，可以指定输出JSON文件名
    ToJson(const std::string& output_filename = "output.json"); // 

    // 析构函数
    ~ToJson(); //  

    // 主处理函数：接收一个输入文件名列表，处理所有文件并生成JSON
    // 如果输出文件无法打开，则返回 false；否则返回 true
    bool process_files(const std::vector<std::string>& input_filenames);

private:
    // 辅助方法声明
    std::string trim(const std::string& str) const;
    bool is_hex_char(char c) const;
    bool is_valid_hex_payload(const std::string& payload, size_t expected_length) const;
    
    // 核心逻辑声明：处理单个输入文件
    void process_single_file(const std::string& input_filename);

    // JSON写入辅助方法声明
    void write_json_header();
    void write_json_footer();
    void write_json_entry(const std::string& address_hex, const std::string& data_hex);

    // 成员变量
    std::string output_filename_;
    std::ofstream outfile_;
    int index_counter_;
    bool first_entry_;
};

#endif // TO_JSON_H
