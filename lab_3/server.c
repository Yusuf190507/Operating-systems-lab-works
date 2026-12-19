#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

static void print(int fd, const char *message) {
    if (write(fd, message, strlen(message)) < 0) {
        // сообщить об ошибке вывода уже некуда
    }
}

// Читает одну строку. 1 - прочитана, 0 - EOF, -1 - ошибка, -2 - слишком длинная 
static int read_line(char *buf, size_t size, size_t *len) {
    bool too_long = false;
    *len = 0;

    while (true) {
        char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) {
            if (*len == 0 && !too_long) return 0;
            break;
        }
        if (c == '\n') break;

        if (*len + 1 < size) buf[(*len)++] = c;
        else too_long = true; 
    }

    buf[*len] = '\0';
    return too_long ? -2 : 1;
}

static bool parse_number(const char *buf, size_t len, long long *result) {
    char *end;
    errno = 0;
    *result = strtoll(buf, &end, 10);

    if (end == buf) {
        print(STDERR_FILENO, "This is not a number, incorrect input.\n");
        return false;
    }
    if (errno == ERANGE) {
        print(STDERR_FILENO, "Number is out of range, incorrect input.\n");
        return false;
    }
    while (*end == ' ' || *end == '\t' || *end == '\r') end++;
    if (end != buf + len) {
        print(STDERR_FILENO, "There are extra symbols after the number, incorrect input.\n");
        return false;
    }
    return true;
}


static bool wait_client(sem_t *response, pid_t pid, int *wstatus, bool *reaped) {
    while (true) {
        struct timespec deadline;
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_nsec += 100000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }

        if (sem_timedwait(response, &deadline) == 0) return true;
        if (errno != ETIMEDOUT && errno != EINTR) return false;

        if (waitpid(pid, wstatus, WNOHANG) == pid) {
            *reaped = true;
            return sem_trywait(response) == 0;
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        print(STDERR_FILENO, "Usage: server filename\n");
        return EXIT_FAILURE;
    }

    char id[32];
    snprintf(id, sizeof(id), "%ld", (long)getpid());
    struct ipc_names names;
    make_names(&names, id);

    int exit_code = EXIT_FAILURE;
    struct shared_data *data = MAP_FAILED;
    sem_t *request = SEM_FAILED;
    sem_t *response = SEM_FAILED;
    pid_t pid = -1;
    bool reaped = false;
    int wstatus = 0;

    shm_unlink(names.shm);
    sem_unlink(names.request);
    sem_unlink(names.response);

    int shm_fd = shm_open(names.shm, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (shm_fd == -1) {
        print(STDERR_FILENO, "Error: shm_open failed.\n");
        if (request != SEM_FAILED) sem_close(request);
        if (response != SEM_FAILED) sem_close(response);
        if (data != MAP_FAILED) munmap(data, sizeof(*data));
        shm_unlink(names.shm);
        sem_unlink(names.request);
        sem_unlink(names.response);
        return exit_code;
    }

    if (ftruncate(shm_fd, sizeof(*data)) == -1) {
        print(STDERR_FILENO, "Error: ftruncate failed.\n");
        close(shm_fd);
        if (request != SEM_FAILED) sem_close(request);
        if (response != SEM_FAILED) sem_close(response);
        if (data != MAP_FAILED) munmap(data, sizeof(*data));
        shm_unlink(names.shm);
        sem_unlink(names.request);
        sem_unlink(names.response);
        return exit_code;
    }

    data = mmap(NULL, sizeof(*data), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    close(shm_fd);  
    if (data == MAP_FAILED) {
        print(STDERR_FILENO, "Error: mmap failed.\n");
        if (request != SEM_FAILED) sem_close(request);
        if (response != SEM_FAILED) sem_close(response);
        if (data != MAP_FAILED) munmap(data, sizeof(*data));
        shm_unlink(names.shm);
        sem_unlink(names.request);
        sem_unlink(names.response);
        return exit_code;
    }

    request = sem_open(names.request, O_CREAT | O_EXCL, 0600, 0);
    response = sem_open(names.response, O_CREAT | O_EXCL, 0600, 0);
    if (request == SEM_FAILED || response == SEM_FAILED) {
        print(STDERR_FILENO, "Error: sem_open failed.\n");
        if (request != SEM_FAILED) sem_close(request);
        if (response != SEM_FAILED) sem_close(response);
        if (data != MAP_FAILED) munmap(data, sizeof(*data));
        shm_unlink(names.shm);
        sem_unlink(names.request);
        sem_unlink(names.response);
        return exit_code;
    }

    pid = fork();
    if (pid == -1) {
        print(STDERR_FILENO, "Fork error.\n");
        if (request != SEM_FAILED) sem_close(request);
        if (response != SEM_FAILED) sem_close(response);
        if (data != MAP_FAILED) munmap(data, sizeof(*data));
        shm_unlink(names.shm);
        sem_unlink(names.request);
        sem_unlink(names.response);
        return exit_code;
    }
    
    if (pid == 0) {
        execl("./client", "client", argv[1], id, (char *)NULL);
        print(STDERR_FILENO, "Error while executing ./client.\n");
        _exit(EXIT_FAILURE);
    }

    bool alive = wait_client(response, pid, &wstatus, &reaped);

    shm_unlink(names.shm);
    sem_unlink(names.request);
    sem_unlink(names.response);

    bool failed = !alive || data->status == ST_ERROR;

    while (!failed) {
        char line[64];
        size_t len;
        int rc = read_line(line, sizeof(line), &len);

        if (rc == 0) break; 
        if (rc == -1) {
            print(STDERR_FILENO, "Error while reading.\n");
            failed = true;
            break;
        }
        if (rc == -2) {
            print(STDERR_FILENO, "Line is too long, incorrect input.\n");
            continue;
        }

        long long number;
        if (!parse_number(line, len, &number)) continue;

        data->number = number;
        data->command = CMD_NUMBER;
        sem_post(request);

        if (!wait_client(response, pid, &wstatus, &reaped)) {
            failed = true;
        } else if (data->status == ST_ERROR) {
            failed = true;
        } else if (data->status == ST_STOP) {
            break;
        }
    }

    if (!reaped) {
        data->command = CMD_EXIT;
        sem_post(request);
        if (waitpid(pid, &wstatus, 0) == -1) {
            print(STDERR_FILENO, "Waitpid error.\n");
            if (request != SEM_FAILED) sem_close(request);
            if (response != SEM_FAILED) sem_close(response);
            if (data != MAP_FAILED) munmap(data, sizeof(*data));
            shm_unlink(names.shm);
            sem_unlink(names.request);
            sem_unlink(names.response);
            return exit_code;
        }
    }

    if (WIFSIGNALED(wstatus)) {
        print(STDOUT_FILENO, "The descendant was killed by signal.\n");
    } else if (failed || !WIFEXITED(wstatus) || WEXITSTATUS(wstatus) != 0) {
        print(STDOUT_FILENO, "The descendant finished with an error.\n");
    } else {
        print(STDOUT_FILENO, "The descendant finished successfully.\n");
        exit_code = EXIT_SUCCESS;
    }
}
