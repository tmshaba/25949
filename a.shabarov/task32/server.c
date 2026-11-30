#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <time.h>
#include <aio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>

#define SOCKET_PATH "./socket"
#define MAX_CLIENTS 100

struct client {
    int fd;
    struct aiocb cb;
    char byte;
    int active;
    int id;
};

static volatile sig_atomic_t keep_running = 1;

static void sig_handler(int sig) {
    (void)sig;
    keep_running = 0;
}

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* Постановка асинхронной заявки на чтение 1 байта */
static int arm_read(struct client *c) {
    memset(&c->cb, 0, sizeof(c->cb));
    c->cb.aio_fildes = c->fd;
    c->cb.aio_buf = &c->byte;
    c->cb.aio_nbytes = 1;
    c->cb.aio_offset = 0;
    c->cb.aio_sigevent.sigev_notify = SIGEV_NONE;

    if (aio_read(&c->cb) == -1) {
        if (errno == EAGAIN || errno == EINPROGRESS) {
            return 0; /* Заявка принята ядром */
        }
        perror("aio_read");
        return -1;
    }
    return 0;
}

int main(void) {
    int server_fd;
    struct sockaddr_un server_addr;
    struct client clients[MAX_CLIENTS];
    int active_count = 0;
    int next_client_id = 1;

    /* Инициализация массива клиентов */
    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].active = 0;
        clients[i].id = 0;
    }

    /* Настройка сигналов завершения */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sig_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    unlink(SOCKET_PATH);

    server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sun_family = AF_UNIX;
    strncpy(server_addr.sun_path, SOCKET_PATH, sizeof(server_addr.sun_path) - 1);

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, 10) == -1) {
        perror("listen");
        close(server_fd);
        unlink(SOCKET_PATH);
        return EXIT_FAILURE;
    }

    /* Делаем ТОЛЬКО слушающий сокет неблокирующим для удобного accept() */
    int sflags = fcntl(server_fd, F_GETFL, 0);
    if (sflags == -1 || fcntl(server_fd, F_SETFL, sflags | O_NONBLOCK) == -1) {
        perror("fcntl server_fd");
        close(server_fd);
        unlink(SOCKET_PATH);
        return EXIT_FAILURE;
    }

    printf("[СЕРВЕР] AIO-сервер запущен на %s\n", SOCKET_PATH);
    printf("[СЕРВЕР] Ctrl+C для остановки.\n");
    fflush(stdout);

    while (keep_running) {
        int did_work = 0;

        /* 1. Прием новых подключений (неблокирующий) */
        while (keep_running) {
            int new_fd = accept(server_fd, NULL, NULL);
            if (new_fd == -1) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                    break; /* Очередь подключений пока пуста */
                }
                perror("accept");
                break;
            }

            /* КРИТИЧНО для Solaris: сбрасываем унаследованный O_NONBLOCK у клиентского сокета */
            int cflags = fcntl(new_fd, F_GETFL, 0);
            if (cflags != -1) {
                fcntl(new_fd, F_SETFL, cflags & ~O_NONBLOCK);
            }

            int slot = -1;
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (clients[i].fd == -1) {
                    slot = i;
                    break;
                }
            }

            if (slot == -1) {
                printf("[СЕРВЕР] Нет свободных слотов, отказ.\n");
                fflush(stdout);
                close(new_fd);
                continue;
            }

            clients[slot].fd = new_fd;
            clients[slot].active = 1;
            clients[slot].id = next_client_id++;
            active_count++;

            printf("[СЕРВЕР] Клиент %d подключён (slot=%d fd=%d). Всего: %d\n",
                   clients[slot].id, slot, new_fd, active_count);
            fflush(stdout);

            if (arm_read(&clients[slot]) == -1) {
                close(new_fd);
                clients[slot].fd = -1;
                clients[slot].active = 0;
                active_count--;
            } else {
                did_work = 1;
            }
        }

        /* 2. Опрос асинхронных заявок всех активных клиентов */
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (!clients[i].active) {
                continue;
            }

            int err = aio_error(&clients[i].cb);

            if (err == EINPROGRESS || err == EAGAIN) {
                continue; /* Заявка ещё выполняется */
            }

            if (err != 0 && err != ECANCELED) {
                /* Реальная ошибка ввода-вывода */
                printf("[СЕРВЕР] Ошибка AIO у клиента %d: %s\n",
                       clients[i].id, strerror(err));
                fflush(stdout);
                close(clients[i].fd);
                clients[i].fd = -1;
                clients[i].active = 0;
                active_count--;
                continue;
            }

            /* err == 0 (заявка завершена) */
            ssize_t n = aio_return(&clients[i].cb);
            if (n > 0) {
                did_work = 1;
                char out = (char)toupper((unsigned char)clients[i].byte);
                write(STDOUT_FILENO, &out, 1);

                /* Ставим следующую заявку на чтение 1 байта */
                if (arm_read(&clients[i]) == -1) {
                    close(clients[i].fd);
                    clients[i].fd = -1;
                    clients[i].active = 0;
                    active_count--;
                }
            } else {
                /* n == 0 (EOF: клиент закрыл соединение) или n < 0 */
                active_count--;
                printf("[СЕРВЕР] Клиент %d отключился (EOF). Осталось: %d\n",
                       clients[i].id, active_count);
                fflush(stdout);
                close(clients[i].fd);
                clients[i].fd = -1;
                clients[i].active = 0;
            }
        }

        /* Если никто ничего не прислал на этой итерации — спим 10 мс, чтобы не грузить CPU */
        if (!did_work) {
            sleep_ms(10);
        }
    }

    printf("\n[СЕРВЕР] Остановка сервера и отмена заявок AIO...\n");
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && clients[i].fd != -1) {
            aio_cancel(clients[i].fd, &clients[i].cb);
            close(clients[i].fd);
        }
    }
    close(server_fd);
    unlink(SOCKET_PATH);

    return EXIT_SUCCESS;
}
