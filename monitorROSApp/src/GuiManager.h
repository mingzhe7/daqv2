// monitorROSApp/src/GuiManager.h
#ifndef GUI_MANAGER_H
#define GUI_MANAGER_H

#include <vector>
#include <mutex>
#include <string>
#include "cudaRingPD.h" // 
#include "ThreadSafeQueue.h" // 包含线程安全队列的头文件
#include "imgui.h"
#include "implot.h"
#include <cstring>



// 用于传递给GUI线程的数据结构
//包含了最终准备好用于绘图的直方图数据
struct SharedPlotData {
    std::mutex mtx;                  // 保护数据的互斥锁
    std::vector<double> heatmap_data; // 经过分箱计算后的一维化数据
    bool data_ready = false;         // 一个标志，表示是否有新数据

    // 图表的维度和坐标轴范围
    int nbins_col = 448;
    int nbins_row = 512;
    double col_min = 0.0;
    double col_max = 448.0;
    double row_min = 0.0;
    double row_max = 512.0;
    std::string rbcp_status_message; 
    bool status_ready = false; // 新增一个标志位，用于表示状态已更新
    std::vector<std::string> udp_responses;
    bool response_ready = {false};
};

class GuiManager {
public:
    GuiManager();
    ~GuiManager();

    void run(); // GUI线程的主函数

    // 修改后的函数，用于接收ParsedData数组
    void updateHeatmapData(const ParsedData* pData, size_t num_elements);
    void updateRbcpStatus(const std::string& message);
    void updateLastUdpResponse(const std::string& response);
    void addUdpResponse(const std::string& response);
    void sendCommand(const std::string& command);
    bool getNextCommand(std::string& command);
    ThreadSafeQueue<std::string> command_queue_;
    void resetHeatmap(); // 用于重置累加数据的接口
        
    void updateCommandList(const std::vector<std::string>& commands);//用于接收来自 rosMonitor 的命令列表 ---
private:
    SharedPlotData shared_data_;
    void render_loop_content();
    void refreshFileList();//扫描指定目录，刷新可用的配置文件列表
    //ImFont* pUdpLogFont_ = nullptr;
    std::mutex accumulation_mtx_; 
    std::vector<std::vector<double>> cumulative_hist_2d_; 
    
    // 将维度定义为成员变量或常量，方便多处使用
    const int nbins_col_ = 448;
    const int nbins_row_ = 512;
    // 配置文件存放的路径
    std::string config_file_path_;
    // 存储扫描到的配置文件名
    std::vector<std::string> config_files_;
    // ImGui下拉框当前选中的文件索引
    int selected_file_index_ = -1;

    ImFont* pMainFont_ = nullptr;//字体成员变量
        // 用于存储和保护预定义命令列表的成员 ---
    std::mutex command_list_mutex_;
    std::vector<std::string> predefined_commands_;
    bool new_command_list_available_ = false;

};

GuiManager* getGuiManager(); // 全局访问点
#endif // GUI_MANAGER_H
