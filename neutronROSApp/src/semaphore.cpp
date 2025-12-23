#include <semaphore.h>
#include <chrono>
#include <iostream>

using namespace sem;
using namespace std;

void semaphore::wait() {
    std::unique_lock<std::mutex> lock(mutex);
    count--;
    if(count<0) {// count is not enough
        //std::cout << "waiting for wakeup." << std::endl;
        condition.wait(lock, [&]()->bool{return wakeups>0;});// suspend and wait ...
        //wakeups = 0; // reset pre signals and wakeup only one
        wakeups--; // count on pre signals to wakeup more than one
    }
}

// do not use it togather with wait()
void semaphore::wait(const int &us) {
    std::unique_lock<std::mutex> lock(mutex);
    count--;
    if(count < 0) {
        condition.wait_for(lock, std::chrono::microseconds(us), [&]()->bool{return wakeups>0;});
        if(wakeups == 0) {
            //cout << "wake up by time." << count << ", " << wakeups << endl;
            count++;
        }
        else {
            //cout << "wake up by signal." <<  count << ", " << wakeups << endl;
            wakeups--;
        }
    }
}

// signal could accumulate upto threshold
void semaphore::signal() {
    std::lock_guard<std::mutex> lock(mutex);
    count++;
    if(count <= 0){// have some thread suspended ?
        //std::cout << "wakeup one waiting." << std::endl;
        wakeups++;
        condition.notify_one();// notify one 
    }
    if(count > threshold)
        count = threshold;
}

// only send signal to waiting threads
void semaphore::signalAll() {
    std::lock_guard<std::mutex> lock(mutex);
    while(++count <= 0) {
        wakeups++;
        condition.notify_one();
    }
    count--;
}

std::ostream& operator<<(std::ostream &out, semaphore &sem) {
    std::lock_guard<std::mutex> lock(sem.mutex);
    out << "semaphore waiting threads count: "<< (-1*sem.count) << std::endl;
    return out;
}
