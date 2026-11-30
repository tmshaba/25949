#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>

#define SOCKET_PATH "./socket"

int main(void) {
    int sock_fd;
    struct sockaddr_un server_addr;

    /* 1. Создаем Unix domain сокет */
    sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock_fd == -1) {
        perror("client: socket failed");
        return EXIT_FAILURE;
    }

    /* 2. Заполняем адрес сервера */
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sun_family = AF_UNIX;
    strncpy(server_addr.sun_path, SOCKET_PATH, sizeof(server_addr.sun_path) - 1);

    /* 3. Подключаемся к серверу */
    if (connect(sock_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1) {
        perror("client: connect failed");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    printf("Подключено к серверу. Отправка сообщений...\n");

    const char *messages[] = {
        "Hello World!\n",
        "This is a Test Message!!!\n",
        "Unix domain sockets are awesome.\n"
    };
    int count = sizeof(messages) / sizeof(messages[0]);

    for (int i = 0; i < count; i++) {
        /* Выводим отправляемый текст без \n для аккуратности */
        char display_buf[256];
        strncpy(display_buf, messages[i], sizeof(display_buf) - 1);
        display_buf[strcspn(display_buf, "\n")] = 0;

        printf("[CLIENT] Отправляю: %s\n", display_buf);
        write(sock_fd, messages[i], strlen(messages[i]));
        usleep(100000); /* 100мс пауза */
    }

    printf("[CLIENT] Все сообщения отправлены. Закрытие соединения...\n");

    /* Закрытие сокета отправляет EOF серверу */
    close(sock_fd);
    return EXIT_SUCCESS;
}
