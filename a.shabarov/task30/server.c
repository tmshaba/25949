#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>

#define SOCKET_PATH "./socket"
#define BUFFER_SIZE 1024

int main(void) {
    int server_fd, client_fd;
    struct sockaddr_un server_addr;

    /* 1. Удаляем старый файл сокета, если он остался */
    unlink(SOCKET_PATH);

    /* 2. Создаем потоковый Unix domain сокет */
    server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("server: socket failed");
        return EXIT_FAILURE;
    }

    /* 3. Настраиваем структуру адреса */
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sun_family = AF_UNIX;
    strncpy(server_addr.sun_path, SOCKET_PATH, sizeof(server_addr.sun_path) - 1);

    /* 4. Привязываем сокет к файлу */
    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1) {
        perror("server: bind failed");
        close(server_fd);
        return EXIT_FAILURE;
    }

    /* 5. Начинаем слушать входящие подключения */
    if (listen(server_fd, 5) == -1) {
        perror("server: listen failed");
        close(server_fd);
        unlink(SOCKET_PATH);
        return EXIT_FAILURE;
    }

    printf("Сервер запущен. Ожидание подключений на %s...\n", SOCKET_PATH);
    fflush(stdout);

    /* 6. Принимаем подключение клиента */
    client_fd = accept(server_fd, NULL, NULL);
    if (client_fd == -1) {
        perror("server: accept failed");
        close(server_fd);
        unlink(SOCKET_PATH);
        return EXIT_FAILURE;
    }

    printf("Клиент подключился!\n");
    fflush(stdout);

    /* 7. Чтение данных от клиента и перевод в верхний регистр */
    char buffer[BUFFER_SIZE];
    ssize_t bytes_read;

    while ((bytes_read = read(client_fd, buffer, sizeof(buffer) - 1)) > 0) {
        for (ssize_t i = 0; i < bytes_read; i++) {
            buffer[i] = (char)toupper((unsigned char)buffer[i]);
        }
        write(STDOUT_FILENO, buffer, bytes_read);
    }

    printf("Клиент отключился. Завершение работы сервера.\n");

    /* 8. Закрываем дескрипторы и удаляем файл сокета */
    close(client_fd);
    close(server_fd);
    unlink(SOCKET_PATH);

    return EXIT_SUCCESS;
}
