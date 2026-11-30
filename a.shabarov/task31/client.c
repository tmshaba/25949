#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>

#define SOCKET_PATH "./socket"

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

int main(int argc, char *argv[]) {
    const char *client_name = (argc > 1) ? argv[1] : "Client";
    int sock_fd;
    struct sockaddr_un server_addr;

    /* Игнорируем SIGPIPE, чтобы не упасть при внезапном закрытии сервера */
    signal(SIGPIPE, SIG_IGN);

    sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock_fd == -1) {
        perror("client: socket failed");
        return EXIT_FAILURE;
    }

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sun_family = AF_UNIX;
    strncpy(server_addr.sun_path, SOCKET_PATH, sizeof(server_addr.sun_path) - 1);

    if (connect(sock_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) == -1) {
        perror("client: connect failed");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    const char *messages[] = {
        "Hello from client!",
        "This is a test message.",
        "Multiplexing with poll() works!"
    };
    int count = sizeof(messages) / sizeof(messages[0]);

    for (int i = 0; i < count; i++) {
        char send_buf[512];
        snprintf(send_buf, sizeof(send_buf), "[%s] %s\n", client_name, messages[i]);
        if (write(sock_fd, send_buf, strlen(send_buf)) == -1) {
            perror("client: write failed");
            break;
        }
        /* Пауза 400 мс, чтобы сообщения от разных клиентов перемешивались наглядно */
        sleep_ms(400);
    }

    close(sock_fd);
    return EXIT_SUCCESS;
}
