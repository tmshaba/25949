#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>

#define SOCKET_PATH "./socket"
#define MAX_CLIENTS 64
#define BUFFER_SIZE 1024

static volatile sig_atomic_t running = 1;

static void sigint_handler(int sig) {
    (void)sig;
    running = 0;
}

int main(void) {
    int server_fd;
    struct sockaddr_un server_addr;
    struct pollfd fds[MAX_CLIENTS + 1];
    nfds_t nfds = 1;
    int client_count = 0;

    /* Настройка обработчика Ctrl+C для корректного завершения и удаления сокета */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* Без SA_RESTART, чтобы poll() прервался по EINTR */
    sigaction(SIGINT, &sa, NULL);

    unlink(SOCKET_PATH);

    server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("server: socket failed");
        return EXIT_FAILURE;
    }

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sun_family = AF_UNIX;
    strncpy(server_addr.sun_path, SOCKET_PATH, sizeof(server_addr.sun_path) - 1);

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1) {
        perror("server: bind failed");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, 10) == -1) {
        perror("server: listen failed");
        close(server_fd);
        unlink(SOCKET_PATH);
        return EXIT_FAILURE;
    }

    /* Инициализируем массив pollfd */
    fds[0].fd = server_fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;

    for (int i = 1; i <= MAX_CLIENTS; i++) {
        fds[i].fd = -1;
        fds[i].events = 0;
        fds[i].revents = 0;
    }

    printf("[СЕРВЕР] Запущен. Ожидание подключений на %s...\n", SOCKET_PATH);
    printf("[СЕРВЕР] Нажмите Ctrl+C для остановки.\n");
    fflush(stdout);

    while (running) {
        int ready = poll(fds, nfds, 1000); /* Таймаут 1000 мс */
        if (ready == -1) {
            if (errno == EINTR) {
                continue; /* Прервано сигналом (например, SIGINT) */
            }
            perror("server: poll failed");
            break;
        }

        if (ready == 0) {
            continue; /* Таймаут: новых событий нет */
        }

        /* 1. Проверяем слушающий сокет на новые подключения */
        if (fds[0].revents & POLLIN) {
            int client_fd = accept(server_fd, NULL, NULL);
            if (client_fd != -1) {
                int added = 0;
                for (int i = 1; i <= MAX_CLIENTS; i++) {
                    if (fds[i].fd == -1) {
                        fds[i].fd = client_fd;
                        fds[i].events = POLLIN;
                        fds[i].revents = 0;
                        if ((nfds_t)(i + 1) > nfds) {
                            nfds = (nfds_t)(i + 1);
                        }
                        client_count++;
                        added = 1;
                        printf("[СЕРВЕР] Новый клиент подключен (fd=%d). Всего: %d\n",
                               client_fd, client_count);
                        fflush(stdout);
                        break;
                    }
                }
                if (!added) {
                    printf("[СЕРВЕР] Лимит клиентов исчерпан, отказ.\n");
                    close(client_fd);
                }
            }
        }

        /* 2. Проверяем всех активных клиентов */
        for (nfds_t i = 1; i < nfds; i++) {
            if (fds[i].fd == -1) {
                continue;
            }

            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                char buffer[BUFFER_SIZE];
                ssize_t bytes_read = 0;

                if (fds[i].revents & POLLIN) {
                    bytes_read = read(fds[i].fd, buffer, sizeof(buffer) - 1);
                }

                if (bytes_read > 0) {
                    buffer[bytes_read] = '\0';
                    for (ssize_t j = 0; j < bytes_read; j++) {
                        buffer[j] = (char)toupper((unsigned char)buffer[j]);
                    }
                    printf("[Клиент %d]: %s", fds[i].fd, buffer);
                    if (buffer[bytes_read - 1] != '\n') {
                        printf("\n");
                    }
                    fflush(stdout);
                } else {
                    /* bytes_read == 0 (EOF) или ошибка/обрыв */
                    if (bytes_read == -1 && errno == EINTR) {
                        continue;
                    }
                    printf("[СЕРВЕР] Клиент %d отключился.\n", fds[i].fd);
                    close(fds[i].fd);
                    fds[i].fd = -1;
                    fds[i].events = 0;
                    client_count--;
                    printf("[СЕРВЕР] Осталось клиентов: %d\n", client_count);
                    fflush(stdout);
                }
            }
        }

        /* Сжимаем правую границу nfds, если хвост массива пустой */
        while (nfds > 1 && fds[nfds - 1].fd == -1) {
            nfds--;
        }
    }

    printf("\n[СЕРВЕР] Завершение работы, очистка ресурсов...\n");
    for (nfds_t i = 0; i < nfds; i++) {
        if (fds[i].fd != -1) {
            close(fds[i].fd);
        }
    }
    unlink(SOCKET_PATH);

    return EXIT_SUCCESS;
}
