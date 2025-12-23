#ifndef semaphore_h
#define semaphore_h 1

#include <string>
#include <mutex>
#include <condition_variable>

namespace sem {
    class semaphore {
        public:
            //semaphore(const int &value=0): count{value}, wakeups{0} {}
            semaphore(const std::string &n="sem", const int &value=0): name{n}, count{value}, threshold{value}, wakeups{0} {}
            void wait();
            void wait(const int &us);
            void signal();
            void signalAll();

            friend std::ostream& operator<<(std::ostream &out, semaphore &sem);

        public:
            std::string name;
            int threshold;
            volatile int count, wakeups;
            std::mutex mutex;
            std::condition_variable condition;
    };
};
#endif
