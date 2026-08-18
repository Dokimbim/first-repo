#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#pragma comment(lib, "ws2_32.lib")

#define PORT 12345
#define BUFFER_SIZE 1024
#define USERNAME_LEN 32

SOCKET sock;

// Global key lang, set once at startup after user inputs A and B
int KEY_A = 7;
int KEY_B = 3;


//Modular inverse of a mod 26 
int mod_inverse(int a, int m) {
    a = ((a % m) + m) % m; // Handle negative a
    for (int x = 1; x < m; x++) // Check if (a*x) % m == 1
        if ((a * x) % m == 1) return x; // If no modular inverse exists return -1
    return -1;
}

int char_to_x(char c) { //Map characters to numbers for encryption
    c = toupper((unsigned char)c); //handle lowercase letters, so 'a' and 'A' both map to 1, 'b' and 'B' to 2
    if (c == '\0')  return -33; // Null terminator, should not be encrypted
    if (c == '\n')  return -23; // Newline, also should not be encrypted
    if (c == ' ')   return -1; // Space, also not encrypted
    if (c == 'Z')   return 0; // Map 'Z' to 0 for easier math, since (0 * a + b) % 26 will give b, which is correct for 'Z'
    return c - 64;
}

char x_to_char(int x) { // Map 0 back to 'Z' for output, since we treated 'Z' as 0 in char_to_x
    if (x == 0) return 'Z';
    return (char)('A' + x - 1);
}

int encrypt_message(const char *src, char *dst, int a, int b) {
    if (mod_inverse(a, 26) == -1) return -1; // Check if a is coprime with 26, if not, di gagana
    int di = 0;
    for (int i = 0; src[i] != '\0' && di < BUFFER_SIZE - 1; i++) {
        int x = char_to_x(src[i]);
        if (x == -1 || x == -23) {
            dst[di++] = src[i]; // If it's a space or newline, keep it as is without encryption
        } else {
            int y = (((x * a) % 26) + b) % 26;
            dst[di++] = x_to_char(y);
        }
    }
    dst[di] = '\0';
    return 0;
}

int decrypt_message(const char *src, char *dst, int a, int b) {
    int a_inv = mod_inverse(a, 26);
    if (a_inv == -1) return -1;
    int di = 0;
    for (int i = 0; src[i] != '\0' && di < BUFFER_SIZE - 1; i++) {
        int y = char_to_x(src[i]);
        if (y == -1 || y == -23) {
            dst[di++] = src[i];
        } else {
            int x = ((a_inv * (y - b)) % 26 + 26) % 26;
            dst[di++] = x_to_char(x);
        }
    }
    dst[di] = '\0';
    return 0;
}


// Check if a buffer looks like a chat message (has "username: " format)
// Returns pointer to the message part after "name: ", or NULL if it's a notif
char *find_message_body(char *buffer) {
    char *colon = strstr(buffer, ": ");
    if (colon == NULL) return NULL;      // no ": " found = notification
    // Make sure the colon isn't at the very start (edge case)
    if (colon == buffer) return NULL;
    return colon + 2;                    // pointer to the text after "name: "
}


//Receive messages 
DWORD WINAPI receive_messages(LPVOID arg) {
    char buffer[BUFFER_SIZE];
    char decrypted[BUFFER_SIZE];
    char display[BUFFER_SIZE];

    while (1) {
        int bytes_received = recv(sock, buffer, BUFFER_SIZE - 1, 0);

        if (bytes_received <= 0) {
            printf("\nDisconnected from server.\n");
            break;
        }

        buffer[bytes_received] = '\0';

        char *body = find_message_body(buffer);

        if (body != NULL) {
            //  decrypt only the body, keep "name: " 
            int prefix_len = (int)(body - buffer);

            if (decrypt_message(body, decrypted, KEY_A, KEY_B) == 0) {
                //prefix + decrypted body
                strncpy(display, buffer, prefix_len);
                display[prefix_len] = '\0';
                strncat(display, decrypted, BUFFER_SIZE - prefix_len - 1);
            } else {
                // show raw so at least something appears
                strncpy(display, buffer, BUFFER_SIZE - 1);
                display[BUFFER_SIZE - 1] = '\0';
            }
        } 
        
        else {
            // (srver notification)print asis
            strncpy(display, buffer, BUFFER_SIZE - 1);
            display[BUFFER_SIZE - 1] = '\0';
        }

        printf("\r%s\n> ", display);
        fflush(stdout);
    }

    return 0;
}


// MAIN
int main() {
    WSADATA wsa;
    struct sockaddr_in server_addr;
    char message[BUFFER_SIZE];
    char encrypted[BUFFER_SIZE];
    char username[USERNAME_LEN];

    // Initialize Winsock
    WSAStartup(MAKEWORD(2, 2), &wsa);

    //Create socket
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == INVALID_SOCKET) {
        printf("Socket creation failed\n");
        return 1;
    }

    //Configure server address
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(PORT);
    inet_pton(AF_INET, "127.0.0.1", &server_addr.sin_addr);

    //Connect
    if (connect(sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
        printf("Connection failed\n");
        return 1;
    }

    //Username
    printf("Enter your username: ");
    fgets(username, USERNAME_LEN, stdin);
    username[strcspn(username, "\r\n")] = '\0';
    send(sock, username, strlen(username), 0);

    //Ask for encryption kys
    printf("Enter A for Ax+B encryption (must be coprime with 26 e.g. 1,3,5,7,9,11,15,17,19,21,23,25): ");
    scanf("%d", &KEY_A);
    printf("Enter B for Ax+B encryption: ");
    scanf("%d", &KEY_B);
    getchar();

    if (mod_inverse(KEY_A, 26) == -1) {
        printf("Warning: A=%d has no modular inverse mod 26. Using A=1 (no encryption).\n", KEY_A);
        KEY_A = 1;
        KEY_B = 0;
    }

    printf("Encryption set: %dx + %d\n", KEY_A, KEY_B);

    // receiving thread
    CreateThread(NULL, 0, receive_messages, NULL, 0, NULL);

    printf("Connected! Type messages (/exit to quit)\n");

    //encrrypt messages before sending...
    while (1) {
        printf("> ");
        fgets(message, BUFFER_SIZE, stdin);
        message[strcspn(message, "\r\n")] = '\0';

        if (strlen(message) == 0) continue;
        if (strcmp(message, "/exit") == 0) break; //since 0 is returned if same

        //send encrypted
        if (encrypt_message(message, encrypted, KEY_A, KEY_B) == 0)
            send(sock, encrypted, strlen(encrypted), 0);
        else
            send(sock, message, strlen(message), 0);
    }

    closesocket(sock);
    WSACleanup();
    printf("Disconnected.\n");
    return 0;
}