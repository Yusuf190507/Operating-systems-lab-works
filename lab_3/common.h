#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>

#define NAME_LEN 64

// Кто что сообщает: command пишет server, status пишет client
enum command { CMD_NUMBER, CMD_EXIT };
enum status { ST_CONTINUE, ST_STOP, ST_ERROR };

struct shared_data {
    long long number;
    enum command command;
    enum status status;
};

struct ipc_names {
    char shm[NAME_LEN];
    char request[NAME_LEN];   // server -> client: данные готовы
    char response[NAME_LEN];  // client -> server: данные обработаны
};

// id (PID сервера) делает имена уникальными для каждой пары процессов
static inline void make_names(struct ipc_names *names, const char *id) {
    snprintf(names->shm, NAME_LEN, "/lab_shm_%s", id);
    snprintf(names->request, NAME_LEN, "/lab_req_%s", id);
    snprintf(names->response, NAME_LEN, "/lab_res_%s", id);
}

#endif
