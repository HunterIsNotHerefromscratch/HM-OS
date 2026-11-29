
#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>

#define HM_RAM_SOCKET "/con/hm-ram.sock"
#define HM_RAM_BUFFER 512

static unsigned long long get_memory(const char *wanted)
{
    FILE *file = fopen("/proc/meminfo", "r");

    if (!file)
        return 0;

    char line[256];
    unsigned long long value = 0;

    while (fgets(line, sizeof(line), file))
    {
        char name[64];
        unsigned long long amount;

        if (sscanf(line, "%63s %llu", name, &amount) != 2)
            continue;

        if (strcmp(name, wanted) == 0)
        {
            value = amount;
            break;
        }
    }

    fclose(file);
    return value;
}

static void answer_request(int client)
{
    char request[HM_RAM_BUFFER] = {0};
    char response[HM_RAM_BUFFER] = {0};

    ssize_t received = read(client, request, sizeof(request) - 1);

    if (received <= 0)
        return;

    request[strcspn(request, "\r\n")] = '\0';

    unsigned long long total = get_memory("MemTotal:");
    unsigned long long free_ram = get_memory("MemFree:");
    unsigned long long available = get_memory("MemAvailable:");

    unsigned long long used =
        total > available ? total - available : 0;

    if (strcmp(request, "TOTAL") == 0)
        snprintf(response, sizeof(response), "%llu kB", total);

    else if (strcmp(request, "FREE") == 0)
        snprintf(response, sizeof(response), "%llu kB", free_ram);

    else if (strcmp(request, "USED") == 0)
        snprintf(response, sizeof(response), "%llu kB", used);

    else if (strcmp(request, "AVAILABLE") == 0)
        snprintf(response, sizeof(response), "%llu kB", available);

    else if (strcmp(request, "ALL") == 0)
        snprintf(response, sizeof(response),
                 "TOTAL=%llu kB\nFREE=%llu kB\n"
                 "USED=%llu kB\nAVAILABLE=%llu kB\n",
                 total, free_ram, used, available);

    else
        snprintf(response, sizeof(response),
                 "ERROR: Unknown RAM request");

    write(client, response, strlen(response));
}

int main(void)
{
    int server;
    struct sockaddr_un address;

    server = socket(AF_UNIX, SOCK_STREAM, 0);

    if (server < 0)
    {
        perror("HM-RAM: socket");
        return 1;
    }

    unlink(HM_RAM_SOCKET);

    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;

    snprintf(address.sun_path, sizeof(address.sun_path),
             "%s", HM_RAM_SOCKET);

    if (bind(server, (struct sockaddr *)&address,
             sizeof(address)) < 0)
    {
        perror("HM-RAM: bind");
        close(server);
        return 1;
    }

    chmod(HM_RAM_SOCKET, 0660);

    if (listen(server, 16) < 0)
    {
        perror("HM-RAM: listen");
        close(server);
        unlink(HM_RAM_SOCKET);
        return 1;
    }

    printf("HM-RAM: Waiting for RAM information requests...\n");

    while (1)
    {
        int client = accept(server, NULL, NULL);

        if (client < 0)
        {
            if (errno == EINTR)
                continue;

            perror("HM-RAM: accept");
            continue;
        }

        answer_request(client);
        close(client);
    }

    return 0;
}
