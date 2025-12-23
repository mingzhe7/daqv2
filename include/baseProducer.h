#ifndef BASE_PRODUCER_H
#define BASE_PRODUCER_H


class BaseProducer {
public:
    /**
     * @brief 虚析构函数对于多态基类至关重要。
     * 它确保当通过基类指针删除派生类对象时，派生类的析构函数能够被正确调用。
     */
    virtual ~BaseProducer() {}

    // ===================================================================
    // 纯虚函数 - 它们定义了类的接口。
    // 派生类必须实现这些方法。
    // ===================================================================

    /**
     * @brief 初始化生产者的所需资源。
     * @return 成功返回 0，失败返回非零值。
     */
    virtual int init() = 0;

    /**
     * @brief 释放由 init 分配的资源。
     * @return 成功返回 0。
     */
    virtual int release() = 0;

    /**
     * @brief 使用必要的参数来配置生产者。
     * @return 成功返回 0，失败返回非零值。
     */
    virtual int configure() = 0;

    /**
     * @brief 在生产者对象被销毁前，执行清理工作。
     * @return 成功返回 0。
     */
    virtual int exit() = 0;

    /**
     * @brief 启动生产者的主执行循环 (例如，在一个新线程中)。
     * @return 成功返回 0，失败返回非零值。
     */
    virtual int start() = 0;

    /**
     * @brief 平稳地停止生产者的执行循环。
     * @return 成功返回 0。
     */
    virtual int stop() = 0;

    /**
     * @brief 执行数据转换步骤 (如果适用)。
     * @return 成功返回 0。
     */
    virtual int conver() = 0;
};

#endif // BASE_PRODUCER_H