/*
 * Group: 4
 * Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
 *          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
 * Date: December 2026
 * Purpose: TCP file-sharing client to send commands (LIST, PUT, GET, DELETE, LOCK, UNLOCK) to fsserver.
 */

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define MAX_BUF (64 * 512 + 512)

int main(int argc, char *argv[]) {
    if (argc < 5) {
        fprintf(stderr, "Usage: %s <server-ip> <port> <username> <command> [arguments]\n", argv[0]);
        return 1;
    }

    const char *server_ip = argv[1];
    int port = atoi(argv[2]);
    const char *username = argv[3];
    const char *command = argv[4];

    char request[MAX_BUF];
    memset(request, 0, sizeof(request));

    if (strcmp(command, "PUT") == 0) {
        if (argc != 7) {
            fprintf(stderr, "Usage for PUT: %s <ip> <port> <user> PUT <localfile> <remotename>\n", argv[0]);
            return 1;
        }
        const char *localfile = argv[5];
        const char *remotename = argv[6];

        FILE *fp = fopen(localfile, "r");
        if (!fp) {
            perror("Failed to open local file");
            return 1;
        }
        char file_content[64 * 512] = {0};
        size_t nread = fread(file_content, 1, sizeof(file_content) - 1, fp);
        file_content[nread] = '\0';
        fclose(fp);

        snprintf(request, sizeof(request), "%s PUT %s\n%s", username, remotename, file_content);
    } else if (argc == 6) {
        snprintf(request, sizeof(request), "%s %s %s\n", username, command, argv[5]);
    } else {
        snprintf(request, sizeof(request), "%s %s\n", username, command);
    }

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons((uint16_t)port);

    if (inet_pton(AF_INET, server_ip, &serv_addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid IP address: %s\n", server_ip);
        close(sock);
        return 1;
    }

    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        close(sock);
        return 1;
    }

    write(sock, request, strlen(request));

    char reply[MAX_BUF];
    ssize_t n;
    while ((n = read(sock, reply, sizeof(reply) - 1)) > 0) {
        reply[n] = '\0';
        printf("%s", reply);
    }

    close(sock);
    return 0;
}