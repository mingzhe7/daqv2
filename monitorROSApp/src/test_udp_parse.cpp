// test_udp_parse.cpp — standalone unit test, 不链接 EPICS
// 编译：g++ -std=c++17 -o test_udp_parse test_udp_parse.cpp
// 运行：./test_udp_parse
#include <cstdint>
#include <cstring>
#include <cassert>
#include <vector>
#include <iostream>

static constexpr uint64_t TPX4_DATA_HEADER      = 0xa0a0a0a0b0b0b0b0ULL;
static constexpr uint64_t TPX4_LASTROUND_HEADER = 0xc0c0c0c0d0d0d0d0ULL;
static constexpr uint64_t PACKET_END_MAGIC      = 0xe0e0e0e0f0f0f0f0ULL;

// === UDPClient 分流判断的纯函数版 ===
enum class Route { TPX4_DATA, RBCP_RESPONSE };
static Route classify(const std::vector<uint8_t>& buf) {
    if (buf.size() < 8) return Route::RBCP_RESPONSE;
    uint64_t head;
    std::memcpy(&head, buf.data(), sizeof(head));
    if (head == TPX4_DATA_HEADER || head == TPX4_LASTROUND_HEADER)
        return Route::TPX4_DATA;
    return Route::RBCP_RESPONSE;
}

// === udpDataPacker packetSize 公式 ===
static uint32_t computePacketSize(const uint8_t* header40) {
    uint64_t sizeField;
    std::memcpy(&sizeField, header40 + 32, sizeof(sizeField));
    return 56 + static_cast<uint32_t>(sizeField) * 8;
}

static std::vector<uint8_t> makeWithHead(uint64_t head, size_t total) {
    std::vector<uint8_t> v(total, 0);
    std::memcpy(v.data(), &head, sizeof(head));
    return v;
}

int main() {
    // 1) magic 命中 → TPX4 路径
    assert(classify(makeWithHead(TPX4_DATA_HEADER, 64))       == Route::TPX4_DATA);
    assert(classify(makeWithHead(TPX4_LASTROUND_HEADER, 64))  == Route::TPX4_DATA);

    // 2) magic 不匹配 → RBCP 路径
    assert(classify(makeWithHead(0x1122334455667788ULL, 64))  == Route::RBCP_RESPONSE);

    // 3) 长度不足 8B → RBCP 路径（避免越界读）
    assert(classify(std::vector<uint8_t>{1, 2, 3})            == Route::RBCP_RESPONSE);

    // 4) packetSize 公式：sizeField=10 → 56 + 80 = 136
    uint8_t hdr[40] = {0};
    uint64_t sizeField = 10;
    std::memcpy(hdr + 32, &sizeField, sizeof(sizeField));
    assert(computePacketSize(hdr) == 136);

    // 5) packetSize 公式：sizeField=0 → 56
    sizeField = 0;
    std::memcpy(hdr + 32, &sizeField, sizeof(sizeField));
    assert(computePacketSize(hdr) == 56);

    std::cout << "test_udp_parse: ALL PASS" << std::endl;
    return 0;
}
