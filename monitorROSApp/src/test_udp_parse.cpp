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
static constexpr uint64_t QT_PACKET_END_MAGIC   = 0xe0e0e0e0ccddeeffULL;

// === UDPClient 分流判断的纯函数版 ===
enum class Route { TPX4_DATA, RBCP_RESPONSE };
static Route classify(const std::vector<uint8_t>& buf) {
    if (buf.size() < 8) return Route::RBCP_RESPONSE;
    if (buf.size() >= 56 &&
        buf[0] == 0xc0 && buf[1] == 0xc0 && buf[2] == 0xc0 && buf[3] == 0xc0 &&
        buf[4] == 0xd0 && buf[5] == 0xd0 && buf[6] == 0xd0 && buf[7] == 0xd0 &&
        buf[buf.size() - 8] == 0xe0 && buf[buf.size() - 7] == 0xe0 &&
        buf[buf.size() - 6] == 0xe0 && buf[buf.size() - 5] == 0xe0 &&
        buf[buf.size() - 4] == 0xcc && buf[buf.size() - 3] == 0xdd &&
        buf[buf.size() - 2] == 0xee && buf[buf.size() - 1] == 0xff) {
        return Route::TPX4_DATA;
    }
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

static std::vector<uint8_t> makeQtLastEmptyEvent() {
    std::vector<uint8_t> v = {
        0xc0, 0xc0, 0xc0, 0xc0, 0xd0, 0xd0, 0xd0, 0xd0,
        0, 0, 0, 0, 0, 0, 3, 0,
        0, 0, 0, 0x48, 0, 0, 0, 0,
        0, 0, 0, 0, 0x03, 0, 0, 0x80,
        0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0x48, 0, 0, 0, 0,
        0xe0, 0xe0, 0xe0, 0xe0, 0xcc, 0xdd, 0xee, 0xff,
    };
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

    // 6) Qt/硬件格式：c0c0c0c0 d0d0d0d0 ... e0e0e0e0 ccddeeff 也是 TPX4 event
    assert(classify(makeQtLastEmptyEvent()) == Route::TPX4_DATA);
    assert(QT_PACKET_END_MAGIC == 0xe0e0e0e0ccddeeffULL);

    std::cout << "test_udp_parse: ALL PASS" << std::endl;
    return 0;
}
