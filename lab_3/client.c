#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "common.h"

static void print(int fd, const char *message) {
    if (write(fd, message, strlen(message)) < 0) {
        // сообщить об ошибке вывода уже некуда 
    }
}

// Вызывается только для num >= 4
static bool is_composite(long long num) {
    if (num % 2 == 0 || num % 3 == 0) return true;

    for (long long i = 5; i <= num / i; i += 6) {
        if (num % i == 0 || num % (i + 2) == 0) return true;
    }
    return false;
}

static bool write_number(int fd, long long num) {
    char buf[32];
    int len = snprintf(buf, sizeof(buf), "%lld\n", num);
    return write(fd, buf, (size_t)len) == len;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        print(STDERR_FILENO, "Usage: client filename id (is started by server)\n");
        return EXIT_FAILURE;
    }

    struct ipc_names names;
    make_names(&names, argv[2]);

    int shm_fd = shm_open(names.shm, O_RDWR, 0);
    if (shm_fd == -1) {
        print(STDERR_FILENO, "Error: shm_open failed.\n");
        return EXIT_FAILURE;
    }
    struct shared_data *data =
        mmap(NULL, sizeof(*data), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    close(shm_fd);
    if (data == MAP_FAILED) {
        print(STDERR_FILENO, "Error: mmap failed.\n");
        return EXIT_FAILURE;
    }

    sem_t *request = sem_open(names.request, 0);
    sem_t *response = sem_open(names.response, 0);
    if (request == SEM_FAILED || response == SEM_FAILED) {
        print(STDERR_FILENO, "Error: sem_open failed.\n");
        if (request != SEM_FAILED) sem_close(request);
        if (response != SEM_FAILED) sem_close(response);
        munmap(data, sizeof(*data));
        return EXIT_FAILURE;
    }

    int exit_code = EXIT_SUCCESS;
    int fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd == -1) {
        print(STDERR_FILENO, "File opening error.\n");
        data->status = ST_ERROR;
        exit_code = EXIT_FAILURE;
    } else {
        data->status = ST_CONTINUE;
    }
    sem_post(response); 

    while (true) {
        if (sem_wait(request) == -1) {
            if (errno == EINTR) continue;
            print(STDERR_FILENO, "Error: sem_wait failed.\n");
            exit_code = EXIT_FAILURE;
            break;
        }
        if (data->command == CMD_EXIT) break;

        long long num = data->number;
        bool stop = false;

        if (num == 0 || num == 1) {
            // не простые и не составные: не пишем и не завершаемся
            data->status = ST_CONTINUE;
        } else if (num < 4 || !is_composite(num)) {  // отрицательное или простое
            data->status = ST_STOP;
            stop = true;
        } else if (!write_number(fd, num)) {
            print(STDERR_FILENO, "File writing error.\n");
            data->status = ST_ERROR;
            exit_code = EXIT_FAILURE;
            stop = true;
        } else {
            data->status = ST_CONTINUE;
        }

        sem_post(response);
        if (stop) break;
    }

    if (fd != -1) close(fd);
    sem_close(request);
    sem_close(response);
    munmap(data, sizeof(*data));
    return exit_code;
}
