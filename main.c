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
    #include <fcntl.h>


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


static socket_t socket_create(
    int address_family,
    int socket_type,
    int protocol
)
{
    socket_t socket_fd = socket(
        address_family,
        socket_type,
        protocol
    );

    if (socket_fd == SOCKET_INVALID) {

#ifdef _WIN32

        fprintf(
            stderr,
            "Socket creation failed: %d\n",
            WSAGetLastError()
        );

#else

        perror("Socket creation failed");

#endif

        return SOCKET_INVALID;
    }

    return socket_fd;
}

static bool socket_bind_ipv4(
    socket_t socket_fd,
    const char *ipv4_address,
    uint16_t port
)
{
    if (socket_fd == SOCKET_INVALID || ipv4_address == NULL) {
        return false;
    }

    struct sockaddr_in address = {0};

    address.sin_family = AF_INET;
    address.sin_port = htons(port);

    // Convert the IPv4 string into its binary representation.
    if (inet_pton(
        AF_INET,
        ipv4_address,
        &address.sin_addr
    ) != 1) {

        fprintf(
            stderr,
            "Invalid IPv4 address: %s\n",
            ipv4_address
        );

        return false;
    }

#ifdef _WIN32

    if (bind(
        socket_fd,
        (const struct sockaddr *)&address,
        (int)sizeof(address)
    ) == SOCKET_ERROR) {

        fprintf(
            stderr,
            "Socket binding failed: %d\n",
            WSAGetLastError()
        );

        return false;
    }

#else

    if (bind(
        socket_fd,
        (const struct sockaddr *)&address,
        (socklen_t)sizeof(address)
    ) == -1) {

        perror("Socket binding failed");

        return false;
    }

#endif

    return true;
}

static bool socket_listen(
    socket_t socket_fd,
    int backlog
)
{
    if (socket_fd == SOCKET_INVALID || backlog <= 0) {
        return false;
    }

#ifdef _WIN32

    if (listen(socket_fd, backlog) == SOCKET_ERROR) {

        fprintf(
            stderr,
            "Socket listen failed: %d\n",
            WSAGetLastError()
        );

        return false;
    }

#else

    if (listen(socket_fd, backlog) == -1) {
        perror("Socket listen failed");
        return false;
    }

#endif

    return true;
}

static socket_t socket_accept(
    socket_t server_socket,
    struct sockaddr_in *client_address
)
{
    if (server_socket == SOCKET_INVALID) {
        return SOCKET_INVALID;
    }

    struct sockaddr_in address = {0};

#ifdef _WIN32

    int address_length = (int)sizeof(address);

#else

    socklen_t address_length = (socklen_t)sizeof(address);

#endif

    socket_t client_socket = accept(
        server_socket,
        (struct sockaddr *)&address,
        &address_length
    );

    if (client_socket == SOCKET_INVALID) {

#ifdef _WIN32

        fprintf(
            stderr,
            "Accept failed: %d\n",
            WSAGetLastError()
        );

#else

        perror("Accept failed");

#endif

        return SOCKET_INVALID;
    }

    if (client_address != NULL) {
        *client_address = address;
    }

    return client_socket;
}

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
    #include <fcntl.h>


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


static socket_t socket_create(
    int address_family,
    int socket_type,
    int protocol
)
{
    socket_t socket_fd = socket(
        address_family,
        socket_type,
        protocol
    );

    if (socket_fd == SOCKET_INVALID) {

#ifdef _WIN32

        fprintf(
            stderr,
            "Socket creation failed: %d\n",
            WSAGetLastError()
        );

#else

        perror("Socket creation failed");

#endif

        return SOCKET_INVALID;
    }

    return socket_fd;
}

static bool socket_bind_ipv4(
    socket_t socket_fd,
    const char *ipv4_address,
    uint16_t port
)
{
    if (socket_fd == SOCKET_INVALID || ipv4_address == NULL) {
        return false;
    }

    struct sockaddr_in address = {0};

    address.sin_family = AF_INET;
    address.sin_port = htons(port);

    // Convert the IPv4 string into its binary representation.
    if (inet_pton(
        AF_INET,
        ipv4_address,
        &address.sin_addr
    ) != 1) {

        fprintf(
            stderr,
            "Invalid IPv4 address: %s\n",
            ipv4_address
        );

        return false;
    }

#ifdef _WIN32

    if (bind(
        socket_fd,
        (const struct sockaddr *)&address,
        (int)sizeof(address)
    ) == SOCKET_ERROR) {

        fprintf(
            stderr,
            "Socket binding failed: %d\n",
            WSAGetLastError()
        );

        return false;
    }

#else

    if (bind(
        socket_fd,
        (const struct sockaddr *)&address,
        (socklen_t)sizeof(address)
    ) == -1) {

        perror("Socket binding failed");

        return false;
    }

#endif

    return true;
}

static bool socket_listen(
    socket_t socket_fd,
    int backlog
)
{
    if (socket_fd == SOCKET_INVALID || backlog <= 0) {
        return false;
    }

#ifdef _WIN32

    if (listen(socket_fd, backlog) == SOCKET_ERROR) {

        fprintf(
            stderr,
            "Socket listen failed: %d\n",
            WSAGetLastError()
        );

        return false;
    }

#else

    if (listen(socket_fd, backlog) == -1) {
        perror("Socket listen failed");
        return false;
    }

#endif

    return true;
}

static socket_t socket_accept(
    socket_t server_socket,
    struct sockaddr_in *client_address
)
{
    if (server_socket == SOCKET_INVALID) {
        return SOCKET_INVALID;
    }

    struct sockaddr_in address = {0};

#ifdef _WIN32

    int address_length = (int)sizeof(address);

#else

    socklen_t address_length = (socklen_t)sizeof(address);

#endif

    socket_t client_socket = accept(
        server_socket,
        (struct sockaddr *)&address,
        &address_length
    );

    if (client_socket == SOCKET_INVALID) {

#ifdef _WIN32

        fprintf(
            stderr,
            "Accept failed: %d\n",
            WSAGetLastError()
        );

#else

        perror("Accept failed");

#endif

        return SOCKET_INVALID;
    }

    if (client_address != NULL) {
        *client_address = address;
    }

    return client_socket;
}

static void socket_close(socket_t socket_fd)
{
    if (socket_fd == SOCKET_INVALID) {
        return;
    }

#ifdef _WIN32

    closesocket(socket_fd);

#else

    close(socket_fd);

#endif
}

static bool socket_set_nonblocking(
    socket_t socket_fd,
    bool enabled
)
{
#ifdef _WIN32

    u_long mode = enabled ? 1UL : 0UL;

    if (ioctlsocket(socket_fd, FIONBIO, &mode) == SOCKET_ERROR) {

        fprintf(
            stderr,
            "Failed to configure socket: %d\n",
            WSAGetLastError()
        );

        return false;
    }

#else

    int flags = fcntl(socket_fd, F_GETFL, 0);

    if (flags == -1) {
        perror("Failed to get socket flags");
        return false;
    }

    int updated_flags;

    if (enabled) {
        updated_flags = flags | O_NONBLOCK;
    } else {
        updated_flags = flags & ~O_NONBLOCK;
    }

    if (fcntl(socket_fd, F_SETFL, updated_flags) == -1) {
        perror("Failed to set socket flags");
        return false;
    }

#endif

    return true;
}

int main(void)
{
    printf("%s v%s\n", APP_NAME, APP_VERSION);

    if (!network_initialize()) {
        return EXIT_FAILURE;
    }

    puts("Networking initialized successfully.");

    // Create the TCP server socket.
    socket_t server_socket = socket_create(
        AF_INET,
        SOCK_STREAM,
        IPPROTO_TCP
    );

    if (server_socket == SOCKET_INVALID) {
        network_cleanup();
        return EXIT_FAILURE;
    }

    puts("TCP socket created successfully.");

    // Bind the server to the local loopback interface.
    if (!socket_bind_ipv4(
        server_socket,
        "127.0.0.1",
        TCP_PORT
    )) {
        socket_close(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    puts("TCP socket bound successfully.");

    // Start listening for incoming connections.
    if (!socket_listen(server_socket, SOMAXCONN)) {
        socket_close(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    puts("TCP server is listening.");
    printf("Address: 127.0.0.1:%d\n", TCP_PORT);

    puts("Waiting for an incoming connection...");

    struct sockaddr_in client_address = {0};

    socket_t client_socket = socket_accept(
        server_socket,
        &client_address
    );

    if (client_socket == SOCKET_INVALID) {
        socket_close(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    char client_ip[INET_ADDRSTRLEN];

    if (inet_ntop(
        AF_INET,
        &client_address.sin_addr,
        client_ip,
        sizeof(client_ip)
    ) == NULL) {
        strcpy(client_ip, "Unknown");
    }

    printf("Client connected: %s:%d\n",
        client_ip,
        ntohs(client_address.sin_port));

    socket_close(client_socket);
    socket_close(server_socket);

    network_cleanup();

    return EXIT_SUCCESS;
}


static ssize_t socket_receive(
    socket_t socket_fd,
    char *buffer,
    size_t buffer_size
)
{
    if (socket_fd == SOCKET_INVALID ||
        buffer == NULL ||
        buffer_size == 0) {
        return -1;
    }

#ifdef _WIN32

    int received = recv(
        socket_fd,
        buffer,
        (int)buffer_size,
        0
    );

    if (received == SOCKET_ERROR) {
        fprintf(
            stderr,
            "Receive failed: %d\n",
            WSAGetLastError()
        );

        return -1;
    }

#else

    ssize_t received = recv(
        socket_fd,
        buffer,
        buffer_size,
        0
    );

    if (received == -1) {

        if (errno == EINTR) {
            return 0;
        }

        perror("Receive failed");
        return -1;
    }

#endif

    return received;
}

static void socket_close(socket_t socket_fd)
{
    if (socket_fd == SOCKET_INVALID) {
        return;
    }

#ifdef _WIN32

    closesocket(socket_fd);

#else

    close(socket_fd);

#endif
}

static bool socket_set_nonblocking(
    socket_t socket_fd,
    bool enabled
)
{
#ifdef _WIN32

    u_long mode = enabled ? 1UL : 0UL;

    if (ioctlsocket(socket_fd, FIONBIO, &mode) == SOCKET_ERROR) {

        fprintf(
            stderr,
            "Failed to configure socket: %d\n",
            WSAGetLastError()
        );

        return false;
    }

#else

    int flags = fcntl(socket_fd, F_GETFL, 0);

    if (flags == -1) {
        perror("Failed to get socket flags");
        return false;
    }

    int updated_flags;

    if (enabled) {
        updated_flags = flags | O_NONBLOCK;
    } else {
        updated_flags = flags & ~O_NONBLOCK;
    }

    if (fcntl(socket_fd, F_SETFL, updated_flags) == -1) {
        perror("Failed to set socket flags");
        return false;
    }

#endif

    return true;
}

int main(void)
{
    printf("%s v%s\n", APP_NAME, APP_VERSION);

    if (!network_initialize()) {
        return EXIT_FAILURE;
    }

    puts("Networking initialized successfully.");

    // Create the TCP server socket.
    socket_t server_socket = socket_create(
        AF_INET,
        SOCK_STREAM,
        IPPROTO_TCP
    );

    if (server_socket == SOCKET_INVALID) {
        network_cleanup();
        return EXIT_FAILURE;
    }

    puts("TCP socket created successfully.");

    // Bind the server to the local loopback interface.
    if (!socket_bind_ipv4(
        server_socket,
        "127.0.0.1",
        TCP_PORT
    )) {
        socket_close(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    puts("TCP socket bound successfully.");

    // Start listening for incoming connections.
    if (!socket_listen(server_socket, SOMAXCONN)) {
        socket_close(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    puts("TCP server is listening.");
    printf("Address: 127.0.0.1:%d\n", TCP_PORT);

    puts("Waiting for an incoming connection...");

    struct sockaddr_in client_address = {0};

    socket_t client_socket = socket_accept(
        server_socket,
        &client_address
    );

    if (client_socket == SOCKET_INVALID) {
        socket_close(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    char client_ip[INET_ADDRSTRLEN];

    if (inet_ntop(
        AF_INET,
        &client_address.sin_addr,
        client_ip,
        sizeof(client_ip)
    ) == NULL) {
        strcpy(client_ip, "Unknown");
    }

    printf("Client connected: %s:%d\n",
        client_ip,
        ntohs(client_address.sin_port));

    socket_close(client_socket);
    socket_close(server_socket);

    network_cleanup();

    return EXIT_SUCCESS;
}