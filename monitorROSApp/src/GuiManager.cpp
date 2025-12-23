// monitorROSApp/src/GuiManager.cpp
#include "GuiManager.h"
// #include "imgui.h"
// #include "implot.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <iostream>
#include <dirent.h> // 用于扫描目录
#include <algorithm> // 用于排序
#include <cmath>
#include <cstring> // 为了 std::memcmp
#include <cstdlib>

// 全局单例指针
static GuiManager* gp_gui_manager = nullptr;

GuiManager* getGuiManager() {
    return gp_gui_manager;
}

namespace {

std::string joinPath(const std::string& base, const std::string& child) {
    if (base.empty()) {
        return child;
    }
    if (base.back() == '/') {
        return base + child;
    }
    return base + "/" + child;
}

std::string getTopPath() {
    const char* top = std::getenv("TOP");
    if (top && *top) {
        return std::string(top);
    }
    return ".";
}

std::string resolveConfigDirectory() {
    return joinPath(joinPath(getTopPath(), "monitorROSApp"), "src");
}

} // namespace

// 这个函数现在会使用新的 ParsedData 结构体大小，所以是正确的
bool isAllZero(const ParsedData& data) {
    const ParsedData zero = {}; // 全零初始化
    return std::memcmp(&data, &zero, sizeof(ParsedData)) == 0;
}

GuiManager::GuiManager() {
    gp_gui_manager = this;
    config_file_path_ = resolveConfigDirectory();
    // 初始化累积直方图的大小
    cumulative_hist_2d_.resize(nbins_row_, std::vector<double>(nbins_col_, 0.0));
}

GuiManager::~GuiManager() {
    gp_gui_manager = nullptr;
}

void GuiManager::updateHeatmapData(const ParsedData* pData, size_t num_elements) {
    if (!pData || num_elements == 0) {
        return;
    }
    
    // 这些常量与绘图逻辑相关，保持不变
    const int nbins_col = 450;
    const int nbins_row = 512;
    const double col_min = 0.0, col_max = 450.0;
    const double row_min = 0.0, row_max = 512.0;

    // --- 1. 线程安全地直接累加到全局累积直方图中 ---
    {
        std::lock_guard<std::mutex> lock(accumulation_mtx_);
                                                             
        for (size_t i = 0; i < num_elements; ++i) {
            const ParsedData& pd = pData[i];
            
            // *** 修改点：移除了旧的 static_assert ***
            // static_assert(sizeof(ParsedData) == 14 * sizeof(int), "Struct has padding!"); // <-- 已移除

            // 核心筛选逻辑保持不变，因为新结构体中仍然包含这些字段
            if (!isAllZero(pd) && pd.Pileup == 0 && pd.Col >= col_min && pd.Col < col_max && pd.Row >= row_min && pd.Row < row_max && pd.EoC <= 223) {
                int col_idx = static_cast<int>(pd.Col);
                int row_idx = static_cast<int>(pd.Row);
                
                col_idx = std::max(0, std::min(col_idx, nbins_col - 1));
                row_idx = std::max(0, std::min(row_idx, nbins_row - 1));
                
                // 直接修改全局累加直方图
                cumulative_hist_2d_[row_idx][col_idx]++;
            }
        }
    }

    // --- 2. 将【累加后】的二维直方图“压平”成一维向量 ---
    std::vector<double> flat_heatmap_data;
    flat_heatmap_data.reserve(nbins_row * nbins_col);
    {
        std::lock_guard<std::mutex> lock(accumulation_mtx_); // 再次加锁以安全读取
        for (int r = 0; r < nbins_row; ++r) {
            flat_heatmap_data.insert(flat_heatmap_data.end(), cumulative_hist_2d_[r].begin(), cumulative_hist_2d_[r].end());
        }
    }

    // --- 3. 线程安全地更新用于渲染的共享数据结构 ---
    {
        std::lock_guard<std::mutex> lock(shared_data_.mtx);
        shared_data_.heatmap_data = std::move(flat_heatmap_data);
        shared_data_.nbins_row = nbins_row;
        shared_data_.nbins_col = nbins_col;
        shared_data_.row_min = row_min;
        shared_data_.row_max = row_max;
        shared_data_.col_min = col_min;
        shared_data_.col_max = col_max;
        shared_data_.data_ready = true;
    }
}


void GuiManager::sendCommand(const std::string& command) {
    command_queue_.push(command);
}

bool GuiManager::getNextCommand(std::string& command) {
    return command_queue_.pop(command);
}

void GuiManager::refreshFileList() {
    config_files_.clear();
    DIR* dir = opendir(config_file_path_.c_str());
    if (dir == nullptr) {
        perror("opendir");
        config_files_.push_back("错误: 无法打开目录!");
        return;
    }

    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string filename = entry->d_name;
        if (filename.length() > 5 && filename.substr(filename.length() - 5) == ".json") {
            config_files_.push_back(filename);
        }
    }
    closedir(dir);
    std::sort(config_files_.begin(), config_files_.end());
}

void GuiManager::updateCommandList(const std::vector<std::string>& commands) {
    std::lock_guard<std::mutex> lock(command_list_mutex_);
    predefined_commands_ = commands;
    new_command_list_available_ = true;
}

void GuiManager::updateRbcpStatus(const std::string& message) {
    std::lock_guard<std::mutex> lock(shared_data_.mtx);
    shared_data_.rbcp_status_message = message;
    shared_data_.status_ready = true;
}

void GuiManager::addUdpResponse(const std::string& response) {
    std::lock_guard<std::mutex> lock(shared_data_.mtx);
    shared_data_.udp_responses.push_back(response);

    if (shared_data_.udp_responses.size() > 100) {
        shared_data_.udp_responses.erase(shared_data_.udp_responses.begin());
    }
    
    shared_data_.response_ready = true;
}

void GuiManager::resetHeatmap() {
    std::lock_guard<std::mutex> lock(accumulation_mtx_);
    for (int r = 0; r < nbins_row_; ++r) {
        std::fill(cumulative_hist_2d_[r].begin(), cumulative_hist_2d_[r].end(), 0.0);
    }
}

// 渲染函数
void GuiManager::render_loop_content() {
    // ===================================================================
    //                  第一个窗口: 热力图 (Heatmap Display)
    // ===================================================================
    ImGui::Begin("Heatmap Display");

    // --- 1a. 热力图的本地数据副本 ---
    static SharedPlotData local_plot_data; 
    {
        std::lock_guard<std::mutex> lock(shared_data_.mtx);
        if (shared_data_.data_ready) {
            local_plot_data.heatmap_data = shared_data_.heatmap_data;
            local_plot_data.nbins_row = shared_data_.nbins_row;
            local_plot_data.nbins_col = shared_data_.nbins_col;
            local_plot_data.row_min = shared_data_.row_min;
            local_plot_data.row_max = shared_data_.row_max;
            local_plot_data.col_min = shared_data_.col_min;
            local_plot_data.col_max = shared_data_.col_max;
            shared_data_.data_ready = false; // 标记数据已被消费
        }
    }

    // --- 1b. 重置按钮 ---
    if (ImGui::Button("Reset Heatmap")) {
        getGuiManager()->resetHeatmap(); 
    }
    ImGui::SameLine();
    ImGui::Text("点击清空所有累积的数据。");
    
    ImGui::Separator();

    // --- 2a. 添加UI控件来切换自动/手动颜色范围 ---
    static bool auto_scale = true;
    ImGui::Checkbox("自动颜色范围 (Auto Scale)", &auto_scale);
    ImGui::SameLine();

    // --- 2b. 手动控制的滑块 ---
    static float manual_scale_max = 10.0f;
    if (auto_scale) {
        ImGui::BeginDisabled();
    }
    ImGui::SliderFloat("手动上限", &manual_scale_max, 1.0f, 1000.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
    if (auto_scale) {
        ImGui::EndDisabled();
    }
    
    // --- 2c. 计算并设置最终的颜色范围 ---
    double scale_min = 0.0;
    double scale_max = 1.0;
    if (auto_scale) {
        if (!local_plot_data.heatmap_data.empty()) {
            double max_val = *std::max_element(local_plot_data.heatmap_data.begin(), local_plot_data.heatmap_data.end());
            scale_max = std::max(1.0, max_val);
        }
    } else {
        scale_max = static_cast<double>(std::max(1.0f, manual_scale_max));
    }

    // --- 3. 绘制热力图 ---
    ImPlot::PushColormap(ImPlotColormap_Jet);
    if (ImPlot::BeginPlot("探测器热力图", ImVec2(-1, -1))) {
        ImPlot::SetupAxesLimits(local_plot_data.col_min, local_plot_data.col_max,
                                local_plot_data.row_min, local_plot_data.row_max,
                                ImGuiCond_Once);

        if (!local_plot_data.heatmap_data.empty()) {
            ImPlot::PlotHeatmap(
                "heatmap",
                local_plot_data.heatmap_data.data(),
                local_plot_data.nbins_row,
                local_plot_data.nbins_col,
                scale_min, scale_max,
                NULL, 
                ImPlotPoint(local_plot_data.col_min, local_plot_data.row_min),
                ImPlotPoint(local_plot_data.col_max, local_plot_data.row_max),
                ImPlotHeatmapFlags_None
            );

            ImGui::SameLine(); 
            ImPlot::ColormapScale("计数", scale_min, scale_max, ImVec2(60, -1));
            
            if (ImPlot::IsPlotHovered()) {
                ImPlotPoint mouse_pos = ImPlot::GetPlotMousePos();
                
                int col_idx = static_cast<int>(round(mouse_pos.x));
                int initial_row_idx = static_cast<int>(round(mouse_pos.y));
                int corrected_row_idx = local_plot_data.nbins_row - 1 - initial_row_idx;

                if (col_idx >= 0 && col_idx < local_plot_data.nbins_col &&
                    corrected_row_idx >= 0 && corrected_row_idx < local_plot_data.nbins_row) 
                {
                    size_t data_idx = corrected_row_idx * local_plot_data.nbins_col + col_idx;
                    if (data_idx < local_plot_data.heatmap_data.size()) {
                        double count = local_plot_data.heatmap_data[data_idx];
                        ImGui::BeginTooltip();
                        ImGui::Text("坐标 (Row, Col): (%d, %d)", corrected_row_idx, col_idx);
                        ImGui::Separator();
                        ImGui::Text("计数值: %.0f", count);
                        ImGui::EndTooltip();
                    }
                }
            }
        }
        ImPlot::EndPlot();
    }
    ImPlot::PopColormap();
    ImGui::End();

    
    // ===================================================================
    //                第二个窗口: UDP响应日志 (UDP Response Log)
    // ===================================================================
    ImGui::Begin("UDP 响应日志");

    static std::vector<std::string> local_udp_responses;
    static bool new_response_received = false;
    {
        std::lock_guard<std::mutex> lock(shared_data_.mtx);
        if (shared_data_.response_ready) {
            local_udp_responses = shared_data_.udp_responses;
            shared_data_.response_ready = false;
            new_response_received = true;
        }
    }
    
    ImGui::BeginChild("ScrollingRegion", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    for (const auto& line : local_udp_responses) {
        ImGui::TextUnformatted(line.c_str());
    }
    if (new_response_received) {
        ImGui::SetScrollHereY(1.0f);
        new_response_received = false;
    }
    ImGui::EndChild();
    ImGui::End();


    // ===================================================================
    //             第三个窗口: ROS Monitor 控制台 (ROS Monitor Controls)
    // ===================================================================
    ImGui::Begin("ROS Monitor Controls");

    ImGui::Text("Manual 'conf' Command");
    ImGui::Separator();
    
    static char command_buf[256] = "some_key=some_value";
    ImGui::InputText("Command String", command_buf, IM_ARRAYSIZE(command_buf));
    if (ImGui::Button("Send 'conf'")) {
        sendCommand(command_buf);
    }
    
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("Load Configuration File");
    
    if (ImGui::Button("Refresh File List")) {
        refreshFileList();
    }
    ImGui::SameLine();
    
    const char* combo_preview_value = (selected_file_index_ >= 0 && selected_file_index_ < config_files_.size()) 
                                      ? config_files_[selected_file_index_].c_str() 
                                      : "Select a file...";

    if (ImGui::BeginCombo("Config Files", combo_preview_value)) {
        for (size_t n = 0; n < config_files_.size(); n++) {
            const bool is_selected = (selected_file_index_ == n);
            if (ImGui::Selectable(config_files_[n].c_str(), is_selected)) {
                selected_file_index_ = n;
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    
    if (ImGui::Button("Load Selected File")) {
        if (selected_file_index_ >= 0 && selected_file_index_ < config_files_.size()) {
            std::string command = "File=" + config_files_[selected_file_index_];
            sendCommand(command);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("Pre-defined Command List");

    static std::vector<std::string> local_command_list;
    {
        std::lock_guard<std::mutex> lock(command_list_mutex_);
        if (new_command_list_available_) {
            local_command_list = predefined_commands_;
            new_command_list_available_ = false;
        }
    }
    
    ImGui::BeginChild("CommandButtons", ImVec2(0, 150), true, ImGuiWindowFlags_HorizontalScrollbar);
    if (local_command_list.empty()) {
        ImGui::Text("No commands loaded.");
    } else {
        for (const auto& cmd : local_command_list) {
            ImGui::PushID(cmd.c_str()); 
            if (ImGui::Button(cmd.c_str(), ImVec2(-1, 0))) {
                printf("GUI button clicked, sending command: %s\n", cmd.c_str());
                sendCommand(cmd);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}


void GuiManager::run() {
    if (!glfwInit()) return;
    GLFWwindow* window = glfwCreateWindow(1280, 720, "monitorROSApp Visualizer", NULL, NULL);
    if (!window) { glfwTerminate(); return; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");
    ImGuiIO& io = ImGui::GetIO();
    (void)io;
    io.Fonts->Clear();
    const char* font_path = "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc";
    float font_size = 30.0f;
    pMainFont_= io.Fonts->AddFontFromFileTTF(font_path, font_size, nullptr, io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    io.Fonts->Build();
    
    ImGui::StyleColorsDark();

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        
        render_loop_content();

        ImGui::Render();
        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
    
    // Cleanup
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
}
