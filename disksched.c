/*
 * OS Assignment: A Shared File System
 * Group: 4
 * Members:
 * Cheryl Waston
 * Raghd Mohammed Mahyoub
 * Liya Haziqah Binti Mohamad Hafiz
 * Efi Suzette Dicken
 * Date: 18/12/2026
 * Purpose: Disk scheduling simulation
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_CYLINDERS 200
#define SECTORS_PER_CYLINDER 100
#define MAX_REQUESTS 100000

/* First Come, First Served */
int fcfs(const int requests[], int n, int head)
{
    int total = 0;
    int current = head;

    printf("\nFCFS Scheduling\n");
    printf("Head path: %d", head);

    for (int i = 0; i < n; i++)
    {
        total += abs(requests[i] - current);
        current = requests[i];

        printf(" -> %d", current);
    }

    printf("\nTotal head movement: %d cylinders\n", total);

    return total;
}


/* Shortest Seek Time First */
int sstf(const int requests[], int n, int head)
{
    int visited[MAX_REQUESTS] = {0};
    int total = 0;
    int current = head;

    printf("\nSSTF Scheduling\n");
    printf("Head path: %d", head);

    for (int i = 0; i < n; i++)
    {
        int nearest = -1;
        int min_distance = NUM_CYLINDERS;

        for (int j = 0; j < n; j++)
        {
            if (!visited[j])
            {
                int distance = abs(requests[j] - current);

                if (distance < min_distance)
                {
                    min_distance = distance;
                    nearest = j;
                }
            }
        }

        visited[nearest] = 1;
        total += min_distance;
        current = requests[nearest];

        printf(" -> %d", current);
    }

    printf("\nTotal head movement: %d cylinders\n", total);

    return total;
}


/* SCAN - moving towards cylinder 0 first */
int scan(const int requests[], int n, int head)
{
    int count[NUM_CYLINDERS] = {0};
    int total = 0;
    int current = head;
    int remaining = n;

    printf("\nSCAN Scheduling\n");
    printf("Head path: %d", head);

    /* Count requests at each cylinder */
    for (int i = 0; i < n; i++)
    {
        count[requests[i]]++;
    }

    /* Move towards cylinder 0 */
    for (int c = head; c >= 0; c--)
    {
        while (count[c] > 0)
        {
            total += abs(c - current);
            current = c;

            printf(" -> %d", current);

            count[c]--;
            remaining--;
        }
    }

    /* Reach cylinder 0 before reversing */
    if (remaining > 0)
    {
        if (current != 0)
        {
            total += current;
            current = 0;

            printf(" -> 0 (turning point)");
        }

        /* Reverse towards higher cylinders */
        for (int c = head + 1; c < NUM_CYLINDERS; c++)
        {
            while (count[c] > 0)
            {
                total += abs(c - current);
                current = c;

                printf(" -> %d", current);

                count[c]--;
                remaining--;
            }
        }
    }

    printf("\nTotal head movement: %d cylinders\n", total);

    return total;
}


/* Read sector requests and convert them into cylinders */
int read_trace(const char *filename, int requests[])
{
    FILE *file = fopen(filename, "r");
    int sector;
    int n = 0;
    int result;

    if (file == NULL)
    {
        perror("Error opening trace file");
        return -1;
    }

    while ((result = fscanf(file, "%d", &sector)) == 1)
    {
        if (sector < 0 ||
            sector >= NUM_CYLINDERS * SECTORS_PER_CYLINDER)
        {
            printf("Error: Invalid sector number %d\n", sector);
            fclose(file);
            return -1;
        }

        if (n >= MAX_REQUESTS)
        {
            printf("Error: Too many requests\n");
            fclose(file);
            return -1;
        }

        requests[n] = sector / SECTORS_PER_CYLINDER;
        n++;
    }

    if (result != EOF || ferror(file))
    {
        printf("Error: Invalid trace file data\n");
        fclose(file);
        return -1;
    }

    fclose(file);

    return n;
}


/* Main program */
int main(void)
{
    int requests[MAX_REQUESTS];
    int n = 0;
    int head;
    int choice;

    printf("====================================\n");
    printf("     DISK SCHEDULING SIMULATOR\n");
    printf("====================================\n");
    printf("1. Textbook example\n");
    printf("2. MiniFAT trace file\n");
    printf("Enter your choice: ");

    if (scanf("%d", &choice) != 1)
    {
        printf("Error: Invalid input\n");
        return 1;
    }

    if (choice == 1)
    {
        int textbook[] = {98, 183, 37, 122, 14, 124, 65, 67};

        n = sizeof(textbook) / sizeof(textbook[0]);

        for (int i = 0; i < n; i++)
        {
            requests[i] = textbook[i];
        }
    }
    else if (choice == 2)
    {
        n = read_trace("trace.txt", requests);

        if (n <= 0)
        {
            printf("Error: No valid requests found\n");
            return 1;
        }
    }
    else
    {
        printf("Error: Invalid choice\n");
        return 1;
    }

    printf("Enter starting head position (0-199): ");

    if (scanf("%d", &head) != 1 ||
        head < 0 || head >= NUM_CYLINDERS)
    {
        printf("Error: Invalid head position\n");
        return 1;
    }

    printf("\nNumber of requests: %d\n", n);
    printf("Starting head position: %d\n", head);

    /* Execute all three scheduling algorithms */
    int fcfs_total = fcfs(requests, n, head);
    int sstf_total = sstf(requests, n, head);
    int scan_total = scan(requests, n, head);

    /* Display comparison */
    printf("\n====================================\n");
    printf("       HEAD MOVEMENT COMPARISON\n");
    printf("====================================\n");
    printf("%-12s %s\n", "Algorithm", "Movement (cylinders)");
    printf("------------------------------------\n");
    printf("%-12s %d\n", "FCFS", fcfs_total);
    printf("%-12s %d\n", "SSTF", sstf_total);
    printf("%-12s %d\n", "SCAN", scan_total);
    printf("====================================\n");

    return 0;
}
