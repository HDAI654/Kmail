#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32

    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX

    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <windows.h>

#else

    #include <sys/types.h>
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
    #include <errno.h>

#endif

#ifdef _WIN32

typedef SOCKET socket_t;

#define SOCKET_INVALID INVALID_SOCKET

#else

typedef int socket_t;

#define SOCKET_INVALID (-1)

#endif



#define APP_NAME                   "Kmail"
#define APP_VERSION                "0.1.0"

#define TCP_PORT                   45871
#define UDP_DISCOVERY_PORT         45872

#define MAX_MESSAGE_LENGTH         1024
#define MAX_HOSTNAME_LENGTH        256
#define MAX_PEERS                  32

#define DISCOVERY_INTERVAL_SECONDS 2
#define PEER_TIMEOUT_SECONDS       8

static bool network_initialize(void)
{
#ifdef _WIN32

    WSADATA wsa_data;

    int result = WSAStartup(
        MAKEWORD(2, 2),
        &wsa_data
    );

    if (result != 0) {
        fprintf(
            stderr,
            "WSAStartup failed: %d\n",
            result
        );

        return false;
    }

    // Verify that Winsock negotiated version 2.2.
    if (LOBYTE(wsa_data.wVersion) != 2 ||
        HIBYTE(wsa_data.wVersion) != 2) {

        WSACleanup();

        fprintf(stderr, "Winsock 2.2 is unavailable.\n");

        return false;
    }

#endif

    return true;
}

static void network_cleanup(void)
{
#ifdef _WIN32

    WSACleanup();

#endif
}

int main(void)
{
    printf("%s v%s\n", APP_NAME, APP_VERSION);

    if (!network_initialize()) {
        return EXIT_FAILURE;
    }

    puts("Networking initialized successfully.");

    network_cleanup();

    return EXIT_SUCCESS;
}