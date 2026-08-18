#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#pragma comment(lib, "ws2_32.lib") // Link with ws2_32.lib for Winsock functions

#define PORT 12345
#define MAX_CLIENTS 10
#define BUFFER_SIZE 1024
#define USERNAME_LEN 32

//A critical section is a synchronization primitive used in multithreaded programming to protect shared resources from concurrent access by multiple threads. It allows only one thread to access a particular section of code or data at a time, ensuring that critical sections of code that modify shared resources are executed by only one
//starting from main function, then handle_client, then broadcast_message, then remove_client, and how they interact with each other.
//The main function sets up the server, listens for incoming connections, and creates a new thread for each client that connects. 
//The handle_client function manages the communication with each individual client, including receiving messages and broadcasting them to other clients. 
//The broadcast_message function sends messages to all connected clients except the sender.
//while the remove_client function safely removes a client from the list of connected clients when they disconnect.
//Windows Sockets, which is a technical specification that defines how Windows network software should access network services, especially TCP/IP. It provides a standardized API for network programming on Windows platforms, allowing developers to create applications that can communicate over a network using sockets.

// STRUCT: Stores client info
typedef struct {
    SOCKET socket; // The client's socket descriptor, which is used to send and receive data from that client.
    char username[USERNAME_LEN];
} Client;

Client clients[MAX_CLIENTS];
int client_count = 0;

// Used to prevent multiple threads modifying clients at the same time
CRITICAL_SECTION clients_mutex; 


// FUNCTION: Broadcast message
// Sends message to all clients except sender
void broadcast_message(const char *message, int length, SOCKET sender_sock) {
    EnterCriticalSection(&clients_mutex);

    for (int i = 0; i < client_count; i++) {
        if (clients[i].socket != sender_sock) {
            send(clients[i].socket, message, length, 0);
        }
    }

    LeaveCriticalSection(&clients_mutex);
}


// FUNCTION: Remove client safely
void remove_client(SOCKET sock) {
    EnterCriticalSection(&clients_mutex);

    for (int i = 0; i < client_count; i++) {
        if (clients[i].socket == sock) {

            // Shift array left to remove client
            for (int j = i; j < client_count - 1; j++) {
                clients[j] = clients[j + 1];
            }

            client_count--;
            break;
        }
    }

    LeaveCriticalSection(&clients_mutex);
}


// THREAD FUNCTION: Handles each client
DWORD WINAPI handle_client(LPVOID arg) {

    SOCKET sock = *(SOCKET*)arg; 
    free(arg); // Free the allocated memory for the socket

    char buffer[BUFFER_SIZE];
    char username[USERNAME_LEN];

    // STEP 1: Receive username
    int bytes_received = recv(sock, username, USERNAME_LEN - 1, 0);

    if (bytes_received <= 0) {
        closesocket(sock);
        return 0;
    }

    username[bytes_received] = '\0';

    // Remove newline if present
    username[strcspn(username, "\r\n")] = '\0';

    // STEP 2: Save client info
    EnterCriticalSection(&clients_mutex);

    for (int i = 0; i < client_count; i++) { // Find the client in the array and update their username
        if (clients[i].socket == sock) {
            strcpy(clients[i].username, username);
            break;
        }
    }

    LeaveCriticalSection(&clients_mutex); // Update username for the client

    printf("%s joined the chat\n", username);

    // Notify others
    char join_msg[BUFFER_SIZE];
    snprintf(join_msg, sizeof(join_msg), "%s has joined the chat\n", username); // Format the join message with the username
    broadcast_message(join_msg, strlen(join_msg), sock);

    // STEP 3: Chat loop
    while (1) {

        int bytes = recv(sock, buffer, BUFFER_SIZE, 0); // Receive message from client.

        if (bytes <= 0) {
            break; // client disconnected
        }

        buffer[bytes] = '\0'; // Null-terminate the received message

        // Remove newline
        buffer[strcspn(buffer, "\r\n")] = '\0';

        // Format message with username
        char message[BUFFER_SIZE + USERNAME_LEN];
        snprintf(message, sizeof(message), "%s: %s\n", username, buffer);

        printf("%s", message);

        broadcast_message(message, strlen(message), sock); // Broadcast the message to all other clients
    }

    //Handle disconnect
    printf("%s disconnected\n", username);

    char leave_msg[BUFFER_SIZE];
    snprintf(leave_msg, sizeof(leave_msg), "%s left the chat\n", username);
    broadcast_message(leave_msg, strlen(leave_msg), sock);

    remove_client(sock);
    closesocket(sock);

    return 0;
}


// MAIN FUNCTION (Server setup)
int main() {

    WSADATA wsa;
    SOCKET server_sock, new_sock;
    struct sockaddr_in server_addr, client_addr;
    int addr_len = sizeof(client_addr);

    WSAStartup(MAKEWORD(2,2), &wsa); // Initializes the Winsock library, which is necessary before using any Winsock functions. MAKEWORD(2,2) specifies that we want to use version 2.2 of the Winsock API.

    InitializeCriticalSection(&clients_mutex); // Initializes the critical section object, which will be used to synchronize access to the clients array and client_count variable.

    // Create socket
    server_sock = socket(AF_INET, SOCK_STREAM, 0);

    // Configure server address
    server_addr.sin_family = AF_INET; // Specifies the address family (IPv4)
    server_addr.sin_addr.s_addr = INADDR_ANY; // Allows the server to accept connections on any of the host's IP addresses
    server_addr.sin_port = htons(PORT); // Converts the port number from host byte order to network byte order, which is necessary for proper communication over the network.

    // Bind socket to port
    bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)); // Associates the socket with the specified port and IP address, allowing it to listen for incoming connections on that port.

    // Start listening for connections
    listen(server_sock, 5);

    printf("Server running on port %d...\n", PORT);

    while (1) {

        // Accept incoming client
        new_sock = accept(server_sock, (struct sockaddr*)&client_addr, &addr_len); // Waits for an incoming connection and returns a new socket for the accepted connection. The client's address information is stored in client_addr, and addr_len is updated with the size of that structure.

        EnterCriticalSection(&clients_mutex); // Lock the critical section to safely modify the clients array and client_count variable

        if (client_count >= MAX_CLIENTS) {
            printf("Max clients reached\n");
            closesocket(new_sock);
            LeaveCriticalSection(&clients_mutex); 
            continue;
        }

        // Add client (username will be filled later)
        clients[client_count].socket = new_sock;
        strcpy(clients[client_count].username, "Anonymous");
        client_count++;

        LeaveCriticalSection(&clients_mutex);

        // Create thread for client
        SOCKET *client_sock = malloc(sizeof(SOCKET)); // Allocate memory for the client's socket to pass to the thread function, since the thread function expects a pointer to a SOCKET. This allows us to safely pass the client's socket to the thread without worrying about it being overwritten by subsequent connections in the main loop.
        *client_sock = new_sock;

        CreateThread(NULL, 0, handle_client, client_sock, 0, NULL); 
        // Creates a new thread to handle the client's communication. The thread will execute the handle_client function, and we pass the client's socket as an argument to that function. This allows the server to handle multiple clients concurrently without blocking the main thread.

        printf("New client connected\n");
    }

    closesocket(server_sock);
    DeleteCriticalSection(&clients_mutex); // Clean up the critical section object, releasing any resources associated with it.
    WSACleanup(); // Cleans up the Winsock library, releasing any resources that were allocated by WSAStartup.

    return 0;
}