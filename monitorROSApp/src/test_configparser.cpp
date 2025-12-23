/**
 * @file test_configparser.cpp
 * @brief IOC shell command to test ConfigParser directly
 */

#include <iocsh.h>
#include <epicsExport.h>
#include <iostream>
#include <string>
#include "ConfigParser.h"

// 外部声明 ConfigParser 全局指针（与 ioc_registrar_new.cpp 中的定义一致）
extern ConfigParserPtr g_pConfigParser;

/**
 * @brief 测试 ConfigParser 的命令处理
 * @param request 请求字符串（JSON格式）
 */
static void testConfigParser(const char* request)
{
    if (!request) {
        std::cerr << "Usage: testConfigParser \"<json_request>\"" << std::endl;
        std::cerr << "Example: testConfigParser '{\"command\":\"test\"}'" << std::endl;
        return;
    }
    
    if (!g_pConfigParser) {
        std::cerr << "ERROR: ConfigParser not initialized!" << std::endl;
        return;
    }
    
    std::cout << "========================================" << std::endl;
    std::cout << "Testing ConfigParser" << std::endl;
    std::cout << "Request: " << request << std::endl;
    std::cout << "========================================" << std::endl;
    
    // 获取 ConfigParser 的字段
    if (g_pConfigParser->pvRequest && g_pConfigParser->pvResponse) {
        // 设置 Request 值
        g_pConfigParser->pvRequest->put(request);
        std::cout << "✓ Request set to: " << request << std::endl;
        
        // 调用 process
        std::cout << "Calling ConfigParser::process()..." << std::endl;
        g_pConfigParser->process();
        std::cout << "✓ process() completed" << std::endl;
        
        // 读取 Response
        std::string response = g_pConfigParser->pvResponse->get();
        std::cout << "========================================" << std::endl;
        std::cout << "Response: " << response << std::endl;
        std::cout << "========================================" << std::endl;
    } else {
        std::cerr << "ERROR: ConfigParser fields not initialized!" << std::endl;
    }
}

// IOC shell 命令注册
static const iocshArg testConfigParserArg0 = {"request", iocshArgString};
static const iocshArg *testConfigParserArgs[] = {&testConfigParserArg0};
static const iocshFuncDef testConfigParserFuncDef = {
    "testConfigParser", 1, testConfigParserArgs
};

static void testConfigParserCallFunc(const iocshArgBuf *args)
{
    testConfigParser(args[0].sval);
}

static void testConfigParserRegister()
{
    iocshRegister(&testConfigParserFuncDef, testConfigParserCallFunc);
}

extern "C" {
    epicsExportRegistrar(testConfigParserRegister);
}

