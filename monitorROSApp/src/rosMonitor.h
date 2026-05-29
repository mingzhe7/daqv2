/**
 *  Filename: rosMonitor.h
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#ifndef rosMonitor_h
#define rosMonitor_h 1
#include "DataDispatcher.h"
#include "HeatmapController.h"
#include "ImagePublisher.h"
#include "rosDevice.h"
//#include "tcpClient.h"
#include "cudaRing1D.h"
#include "DMAClient.h"
#include "UDPClient.h"
#include "cudaRingPD.h"
#include "eventBuild.h"
#include "rbcpConfig.h"
class GuiManager; // GUI stripped
#include "rawProducer.h"
#include "eventProducer.h"
#include <sstream> // 需要包含 sstream 用于格式化字符串
#include <iomanip> // 需要包含 iomanip 用于设置十六进制格式
#include <memory>
class rosMonitor : public rosDevice {
    public:
        rosMonitor(const std::string& cf="config.json", const std::string& n="rosMonitor", const int* rs=NULL, const int* qs=NULL, const int& pl=0);
        virtual ~rosMonitor();
        std::string getStatusString() const; // 返回 "running", "stopped" 等
        double getUptime() const;
        uint64_t getEventCount() const;
        double getDataRate() const;
        double getTemperature() const;
        /**
        * @brief 处理所有来自 ConfigParser 的网络命令。
        */
        std::string deviceCtrl(const std::string& request);
        /**
        * @brief 支持回调的 deviceCtrl 重载版本，用于异步读取命令
        */
        std::string deviceCtrl(const std::string& request,
                              void (*callback)(const std::string&, const std::string&, void*),
                              void* user_data);

        // 用于ioc_registrar_new.cpp设置已注册的ImagePublisher和HeatmapController
        void setImagePublisher(std::shared_ptr<ImagePublisher> publisher) {
            pEpicsServer = publisher;
        }

        void setHeatmapController(HeatmapController* controller) {
            pHeatmapController = controller;
        }

        config::configManager* getConfigManager() const {
            return pConfig;
        }

        const std::string& getConfigPath() const {
            return conf;
        }

        // 用于在 HeatmapController 设置后重新创建 DataDispatcher
        void recreateDataDispatcher();
        
    protected:
        virtual int init(void* ret=NULL, void* param[]=NULL);
        virtual int release(void* ret=NULL, void* param[]=NULL);
        virtual int configure(void* ret=NULL, void* param[]=NULL);
        virtual int start(void* ret=NULL, void* param[]=NULL);
        virtual int stop(void* ret=NULL, void* param[]=NULL);
        virtual int exit(void* ret=NULL, void* param[]=NULL);
        //virtual int cotf(void* ret=NULL, void* param[]=NULL);
        //virtual int reset(void* ret=NULL, void* param[]=NULL);
        //virtual int except(void* ret=NULL, void* param[]=NULL);
        void onUdpDataReceived(const std::vector<uint8_t>& data, const std::string& ip, int port);

        void fetchAndUpdateGuiCommands();
        void loadSequencesFromManifest();
    private:
        //tcpClient *pTCP;
        std::string conf;
        
        // 用于存储读取请求的回调信息
        struct ReadCallbackInfo {
            std::string registerName;
            std::string deviceId;
            void (*callback)(const std::string&, const std::string&, void*);
            void* user_data;
        };
        ReadCallbackInfo m_pending_read_callback;

        int isMetaOn;
        //static rosMonitor *pMonitor;

        int ringNum;
        bool isRing;
        const int *ringSize;
        std::vector<dataRing*> *pRing;
        cudaRing1D *pR1D1, *pR1D2;
        cudaRingPD *pRP1;
        eventBuild *pBuild;
        DMAClient *pDma;
        UDPClient *pUdp = nullptr;
        std::string dataSource = "dma";   // "dma" 或 "udp"，从 config.json 读
        rbcpConfig *pRbcp;
        bool isConfigured;
        GuiManager* pGui;
        DataDispatcher* pDispatcher; 
        rawProducer* pRawProducer;
        eventProducer* pEventProducer;
        HeatmapController* pHeatmapController;
        std::shared_ptr<ImagePublisher> pEpicsServer;
        // std::unique_ptr<StreamPool> m_streamPool;



};

#endif
