/*
 * Group: 4
 * Members: Liya Haziqah Binti Mohamad Hafiz (1002371688), Efi Suzette Dicken (1301852270),
 *          Cheryl Waston (1002268149), Raghd Mohammed Mahyoub (1002268809)
 * Date: December 2026
 * Purpose: Iterative TCP file-sharing server with in-memory file locking backed by MiniFAT.
 */

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include "MiniFAT.h"

#define MAX_FILES 64
#define MAX_NAME 24
#define MAX_USER 32
#define MAX_CMD 256
#define MAX_FILE_BYTES (64 * 512) /* 64 clusters * 512 bytes */

typedef struct {
    char filename[MAX_NAME];
    char owner[MAX_USER];
    int is_locked;
} LockEntry;

static LockEntry lock_table[MAX_FILES];
static int server_fd = -1;

void handle_sigint(int sig) {
    (void)sig;
    printf("\nShutting down server and saving disk...\n");
    FS_Unmount();
    if (server_fd != -1) close(server_fd);
    exit(0);
}

int find_lock(const char *name) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (lock_table[i].is_locked && strcmp(lock_table[i].filename, name) == 0) {
            return i;
        }
    }
    return -1;
}

int add_lock(const char *name, const char *user) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (!lock_table[i].is_locked) {
            strncpy(lock_table[i].filename, name, MAX_NAME - 1);
            lock_table[i].filename[MAX_NAME - 1] = '\0';
            strncpy(lock_table[i].owner, user, MAX_USER - 1);
            lock_table[i].owner[MAX_USER - 1] = '\0';
            lock_table[i].is_locked = 1;
            return 0;
        }
    }
    return -1;
}

void remove_lock(const char *name) {
    int idx = find_lock(name);
    if (idx != -1) {
        lock_table[idx].is_locked = 0;
        lock_table[idx].filename[0] = '\0';
        lock_table[idx].owner[0] = '\0';
    }
}

void process_client(int client_fd) {
    char buffer[MAX_FILE_BYTES + MAX_CMD];
    memset(buffer, 0, sizeof(buffer));

    ssize_t n = read(client_fd, buffer, sizeof(buffer) - 1);
    if (n <= 0) return;

    /* Split header line from optional payload (for PUT) */
    char *newline = strchr(buffer, '\n');
    char *payload = NULL;
    if (newline) {
        *newline = '\0';
        payload = newline + 1;
    }

    char user[MAX_USER] = {0};
    char cmd[16] = {0};
    char arg1[MAX_NAME] = {0};

    int parsed = sscanf(buffer, "%31s %15s %23s", user, cmd, arg1);
    if (parsed < 2) {
        write(client_fd, "ERROR INVALID_COMMAND\n", 22);
        return;
    }

    char reply[MAX_FILE_BYTES + 512];
    memset(reply, 0, sizeof(reply));

    if (strcmp(cmd, "LIST") == 0) {
        char list_buf[4096] = {0};
        int count = F_List(list_buf, sizeof(list_buf));
        if (count < 0) {
            snprintf(reply, sizeof(reply), "ERROR LIST_FAILED\n");
        } else {
            snprintf(reply, sizeof(reply), "OK (%d files)\n%s\nLocks:\n", count, list_buf);
            int any_lock = 0;
            for (int i = 0; i < MAX_FILES; i++) {
                if (lock_table[i].is_locked) {
                    char line[128];
                    snprintf(line, sizeof(line), "  %s -> locked by %s\n",
                             lock_table[i].filename, lock_table[i].owner);
                    strncat(reply, line, sizeof(reply) - strlen(reply) - 1);
                    any_lock = 1;
                }
            }
            if (!any_lock) {
                strncat(reply, "  (none)\n", sizeof(reply) - strlen(reply) - 1);
            }
        }
    } else if (strcmp(cmd, "LOCK") == 0 && parsed == 3) {
        int idx = find_lock(arg1);
        if (idx != -1 && strcmp(lock_table[idx].owner, user) != 0) {
            snprintf(reply, sizeof(reply), "ERROR LOCKED by %s\n", lock_table[idx].owner);
        } else {
            if (idx == -1) add_lock(arg1, user);
            snprintf(reply, sizeof(reply), "OK\n");
        }
    } else if (strcmp(cmd, "UNLOCK") == 0 && parsed == 3) {
        int idx = find_lock(arg1);
        if (idx == -1 || strcmp(lock_table[idx].owner, user) != 0) {
            snprintf(reply, sizeof(reply), "ERROR NOT_OWNER\n");
        } else {
            remove_lock(arg1);
            snprintf(reply, sizeof(reply), "OK\n");
        }
    } else if (strcmp(cmd, "PUT") == 0 && parsed == 3) {
        int idx = find_lock(arg1);
        if (idx != -1 && strcmp(lock_table[idx].owner, user) != 0) {
            snprintf(reply, sizeof(reply), "ERROR LOCKED by %s\n", lock_table[idx].owner);
        } else {
            /* Recreate file cleanly before writing */
            F_Delete(arg1);
            if (F_Create(arg1) < 0) {
                snprintf(reply, sizeof(reply), "ERROR CREATE_FAILED\n");
            } else {
                int fd = F_Open(arg1);
                if (fd < 0) {
                    snprintf(reply, sizeof(reply), "ERROR OPEN_FAILED\n");
                } else {
                    int data_len = payload ? (int)strlen(payload) : 0;
                    int written = F_Write(fd, payload ? payload : "", data_len);
                    F_Close(fd);
                    FS_Unmount(); /* Persist immediately */
                    FS_Mount("shared.disk", FIRST_FIT);
                    if (written < 0) {
                        snprintf(reply, sizeof(reply), "ERROR WRITE_FAILED\n");
                    } else {
                        snprintf(reply, sizeof(reply), "OK\n");
                    }
                }
            }
        }
    } else if (strcmp(cmd, "GET") == 0 && parsed == 3) {
        int fd = F_Open(arg1);
        if (fd < 0) {
            snprintf(reply, sizeof(reply), "ERROR NOT_FOUND\n");
        } else {
            char file_data[MAX_FILE_BYTES] = {0};
            int bytes_read = F_Read(fd, file_data, sizeof(file_data) - 1);
            F_Close(fd);
            if (bytes_read < 0) {
                snprintf(reply, sizeof(reply), "ERROR READ_FAILED\n");
            } else {
                file_data[bytes_read] = '\0';
                snprintf(reply, sizeof(reply), "OK\n%s\n", file_data);
            }
        }
    } else if (strcmp(cmd, "DELETE") == 0 && parsed == 3) {
        int idx = find_lock(arg1);
        if (idx != -1 && strcmp(lock_table[idx].owner, user) != 0) {
            snprintf(reply, sizeof(reply), "ERROR LOCKED by %s\n", lock_table[idx].owner);
        } else {
            if (F_Delete(arg1) < 0) {
                snprintf(reply, sizeof(reply), "ERROR NOT_FOUND\n");
            } else {
                remove_lock(arg1);
                snprintf(reply, sizeof(reply), "OK\n");
            }
        }
    } else {
        snprintf(reply, sizeof(reply), "ERROR UNKNOWN_COMMAND\n");
    }

    write(client_fd, reply, strlen(reply));
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <diskfile> <port>\n", argv[0]);
        return 1;
    }

    const char *diskfile = argv[1];
    int port = atoi(argv[2]);

    signal(SIGINT, handle_sigint);
    memset(lock_table, 0, sizeof(lock_table));

    if (FS_Mount((char *)diskfile, FIRST_FIT) < 0) {
        fprintf(stderr, "Failed to mount disk: %s\n", diskfile);
        return 1;
    }

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons((uint16_t)port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen");
        return 1;
    }

    printf("fsserver listening on port %d using disk '%s'...\n", port, diskfile);

    /* Iterative server loop: accept -> handle one request -> close */
    while (1) {
        int client_fd = accept(server_fd, NULL, NULL);
        if (client_fd < 0) continue;
        process_client(client_fd);
        close(client_fd);
    }

    return 0;
}
