#include <iostream>
#include <string>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <random>
#include <chrono>
#include <thread>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <semaphore.h>
#include <csignal>
#include <cerrno>
#include<time.h>

using namespace std;

#define SHM_NAME "/lab4_buffer"

volatile sig_atomic_t stop_requested = 0;

void handle_signal(int signal_number) {
    (void)signal_number;
    stop_requested = 1;
}

struct PriceUpdate {
    char commodity[11];
    double price;
};

struct alignas(PriceUpdate) SharedData {
    sem_t mutex;
    sem_t empty;
    sem_t full;

    int in;
    int out;
    int capacity;
};

// Print timestamped log messages to stderr
void log_message(string commodity, string message) {

    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);

    tm current_time;
    localtime_r(&now.tv_sec, &current_time);

    char timestamp[30];

    strftime(timestamp, sizeof(timestamp),
             "%m/%d/%Y %H:%M:%S", &current_time);

    fprintf(stderr, "[%s.%03ld] %s: %s\n",
            timestamp, now.tv_nsec / 1000000,
            commodity.c_str(), message.c_str());
}

int main(int argc, char* argv[]) {

    struct sigaction sa = {};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    if (sigaction(SIGINT, &sa, nullptr) == -1) {
        perror("sigaction");
        return 1;
    }

    if (argc != 6) {
        cerr << "Wrong number of arguments!" << endl;
        return 1;
    }

    string commodity = argv[1];
    double mean = stod(argv[2]);
    double stddev = stod(argv[3]);
    int sleep_ms = stoi(argv[4]);
    int capacity = stoi(argv[5]);

 
    if (commodity.empty() || commodity.length() > 10 ||
        stddev <= 0 || sleep_ms <= 0 || capacity <= 0) {
        cerr << "Invalid arguments!" << endl;
        return 1;
    }

    random_device rd;
    mt19937 gen(rd());
    normal_distribution<double> dist(mean, stddev);

    int shm_fd = shm_open(SHM_NAME, O_RDWR, 0666);

    if (shm_fd == -1) {
        perror("shm_open");
        return 1;
    }

    size_t shm_size = sizeof(SharedData)
                    + capacity * sizeof(PriceUpdate);
 
   // check actual shared memory size 
    struct stat shm_stat;

    if (fstat(shm_fd, &shm_stat) == -1 ||
        shm_stat.st_size < (off_t)shm_size) {

        perror("Shared memory size check");
        close(shm_fd);
        return 1;
    }

    // Map shared memory
    void* ptr = mmap(NULL, shm_size,
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED, shm_fd, 0);

    if (ptr == MAP_FAILED) {
        perror("mmap");
        close(shm_fd);
        return 1;
    }

    close(shm_fd);

    SharedData* shared = (SharedData*)ptr;

    // Check buffer size
    if (shared->capacity != capacity) {

        cerr << "Buffer size mismatch!" << endl;
        munmap(ptr, shm_size);
        return 1;
    }

    PriceUpdate* buffer = (PriceUpdate*)(shared + 1);

    while (!stop_requested) {

        // Generate random price
        double price = dist(gen);

        log_message(commodity,
                    "generating a new value " + to_string(price));

        // Prepare price information
        PriceUpdate item{};

        strncpy(item.commodity, commodity.c_str(), 10);
        item.commodity[10] = '\0';

        item.price = price;

        // Wait for an empty slot
        if (sem_wait(&shared->empty) == -1) {
            if (errno == EINTR && stop_requested)
                break;

            perror("sem_wait empty");
            munmap(ptr, shm_size);
            return 1;
        }

        log_message(commodity,
                    "trying to get mutex on shared buffer");

        // Lock the buffer
        if (sem_wait(&shared->mutex) == -1) {
            sem_post(&shared->empty);

            if (errno == EINTR && stop_requested)
                break;

            perror("sem_wait mutex");
            munmap(ptr, shm_size);
            return 1;
        }

        // If Ctrl+C arrived while waiting for the mutex, release
        // the resources acquired for this buffer operation.
        if (stop_requested) {
            sem_post(&shared->mutex);
            sem_post(&shared->empty);
            break;
        }

        // Insert price into buffer
        buffer[shared->in] = item;

        // Move to next position
        shared->in = (shared->in + 1) % shared->capacity;

        log_message(commodity,
                    "placing " + to_string(price) +
                    " on shared buffer");

        // Unlock the buffer
        if (sem_post(&shared->mutex) == -1) {
            perror("sem_post mutex");
            munmap(ptr, shm_size);
            return 1;
        }

	// Notify consumer that an item is available
        if (sem_post(&shared->full) == -1) {
            perror("sem_post full");
            munmap(ptr, shm_size);
            return 1;
}

        // Sleep before generating the next price
        log_message(commodity,
                    "sleeping for " + to_string(sleep_ms) + " ms");

        this_thread::sleep_for(
            chrono::milliseconds(sleep_ms)
        );
    }

    munmap(ptr, shm_size);

    return 0;
}
