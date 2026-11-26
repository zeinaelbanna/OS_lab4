#include <iostream>
#include <string>
#include <cstdlib>
#include <cstdio>
#include <iomanip>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <semaphore.h>

using namespace std;

#define SHM_NAME "/lab4_buffer"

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

// Information for each commodity
struct CommodityStats {
    double readings[5];
    int count;
    int next;

    double currentPrice;
    double avgPrice;

    string priceArrow;
    string avgArrow;
};

string getArrow(double current, double previous) {

    if (current > previous)
        return "↑";

    if (current < previous)
        return "↓";

    return "→";
}

int main(int argc, char* argv[]) {

    if (argc != 2) {
        cerr << "Wrong number of arguments!" << endl;
        return 1;
    }

    int capacity = stoi(argv[1]);

    if (capacity <= 0) {
        cerr << "Invalid buffer size!" << endl;
        return 1;
    }

    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_EXCL | O_RDWR, 0666);

    if (shm_fd == -1) {
        perror("shm_open");
        return 1;
    }

    size_t shm_size = sizeof(SharedData) + capacity * sizeof(PriceUpdate);

    // Set shared memory size
    if (ftruncate(shm_fd, (off_t)shm_size) == -1) {
        perror("ftruncate");
        close(shm_fd);
        shm_unlink(SHM_NAME);
        return 1;
    }

    // Map shared memory
    void* ptr = mmap(NULL, shm_size,
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED, shm_fd, 0);

    if (ptr == MAP_FAILED) {
        perror("mmap");
        close(shm_fd);
        shm_unlink(SHM_NAME);
        return 1;
    }

    close(shm_fd);

    SharedData* shared = (SharedData*)ptr;

    // Initialize buffer information
    shared->in = 0;
    shared->out = 0;
    shared->capacity = capacity;

    // Initialize semaphores
    if (sem_init(&shared->mutex, 1, 1) == -1) {
        perror("sem_init mutex");
        munmap(ptr, shm_size);
        shm_unlink(SHM_NAME);
        return 1;
    }

    if (sem_init(&shared->empty, 1, capacity) == -1) {
        perror("sem_init empty");
        sem_destroy(&shared->mutex);
        munmap(ptr, shm_size);
        shm_unlink(SHM_NAME);
        return 1;
    }

    if (sem_init(&shared->full, 1, 0) == -1) {
        perror("sem_init full");
        sem_destroy(&shared->empty);
        sem_destroy(&shared->mutex);
        munmap(ptr, shm_size);
        shm_unlink(SHM_NAME);
        return 1;
    }

    // Access the buffer
    PriceUpdate* buffer = (PriceUpdate*)(shared + 1);

    // names in alphabetical order
    string commodityNames[11] = {
        "ALUMINIUM",
        "COPPER",
        "COTTON",
        "CRUDEOIL",
        "GOLD",
        "LEAD",
        "MENTHAOIL",
        "NATURALGAS",
        "NICKEL",
        "SILVER",
        "ZINC"
    };

    // Initialize statistics
    CommodityStats stats[11] = {};

    for (int i = 0; i < 11; i++) {
        stats[i].priceArrow = "-";
        stats[i].avgArrow = "-";
    }

    while (true) {

        // Wait for an available item
        if (sem_wait(&shared->full) == -1) {
            perror("sem_wait full");
            break;
        }

        // Lock the buffer
        if (sem_wait(&shared->mutex) == -1) {
            perror("sem_wait mutex");
            sem_post(&shared->full);
            break;
        }

        // Read item from buffer
        PriceUpdate item = buffer[shared->out];

        // Move to the next position
        shared->out = (shared->out + 1) % shared->capacity;

        // Unlock the buffer
        sem_post(&shared->mutex);

        // Tell producers that a slot is empty
        sem_post(&shared->empty);

        // Find the commodity
        int index = -1;

        for (int i = 0; i < 11; i++) {

            if (commodityNames[i] == item.commodity) {
                index = i;
                break;
            }
        }

        // Ignore unknown commodities
        if (index == -1)
            continue;

        // Save previous values
        double previousPrice = stats[index].currentPrice;
        double previousAvg = stats[index].avgPrice;

        // Check first reading
        bool firstReading = (stats[index].count == 0);

        // Update current price
        stats[index].currentPrice = item.price;

        // Store new reading
        stats[index].readings[stats[index].next] = item.price;

        // Move to next position
        stats[index].next = (stats[index].next + 1) % 5;

        // Update count
        if (stats[index].count < 5)
            stats[index].count++;

        // Calculate average
        double sum = 0;

        for (int i = 0; i < stats[index].count; i++) {
            sum += stats[index].readings[i];
        }

        stats[index].avgPrice = sum / stats[index].count;

        // Calculate arrows
        if (!firstReading) {

            stats[index].priceArrow =
                getArrow(stats[index].currentPrice, previousPrice);

            stats[index].avgArrow =
                getArrow(stats[index].avgPrice, previousAvg);
        }

        // Clear screen
        cout << "\033[1;1H\033[2J";

        // Display dashboard
        cout << "==============================================" << endl;

        cout << left << setw(14) << "Commodity"
             << right << setw(12) << "Price"
             << setw(9) << "Trend"
             << setw(12) << "AvgPrice"
             << setw(9) << "Trend" << endl;

        cout << "----------------------------------------------" << endl;

        cout << fixed << setprecision(2);

        // Display all commodities
        for (int i = 0; i < 11; i++) {

            cout << left << setw(14) << commodityNames[i];

            cout << right
                 << setw(12) << stats[i].currentPrice
                 << setw(9) << stats[i].priceArrow
                 << setw(12) << stats[i].avgPrice
                 << setw(9) << stats[i].avgArrow
                 << endl;
        }

        cout << "==============================================" << endl;

        cout << flush;
    }

    return 0;
}
