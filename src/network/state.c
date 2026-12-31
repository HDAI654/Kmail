#include "kmail.h"

/* One shared state instance is used by all networking and UI modules. */
volatile bool g_running = true;
socket_t g_listen_socket = SOCKET_INVALID;
socket_t g_discovery_socket = SOCKET_INVALID;
char g_local_id[PEER_ID_LENGTH + 1];
char g_local_name[MAX_NAME_LENGTH + 1];
peer_t g_peers[MAX_PEERS];
mutex_t g_peers_mutex;
mutex_t g_output_mutex;
