
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>
#include <time.h>

#define MAX_INPUT 4096
#define MAX_ARGS 64

#define PERMISSION_FILE "/HM-OS/con/plz-permissions.conf"
#define LOG_FILE "/HM-OS/logs/plz.log"

static void LogEvent(const char *event, const char *program)
{
    FILE *log = fopen(LOG_FILE, "a");

    if (!log)
        return;

    time_t now = time(NULL);
    struct tm *time_info = localtime(&now);
    char timestamp[64] = "unknown";

    if (time_info)
        strftime(timestamp, sizeof(timestamp),
                 "%Y-%m-%d %H:%M:%S", time_info);

    fprintf(log, "[%s] UID=%ld EVENT=%s PROGRAM=%s\n",
            timestamp, (long)getuid(), event, program);

    fclose(log);
}

static int IsAuthorized(void)
{
    FILE *file = fopen(PERMISSION_FILE, "r");

    if (!file)
        return 0;

    char line[128];
    char expected[32];

    snprintf(expected, sizeof(expected),
             "ALLOW_UID=%ld", (long)getuid());

    int authorized = 0;

    while (fgets(line, sizeof(line), file))
    {
        line[strcspn(line, "\r\n")] = '\0';

        if (strcmp(line, expected) == 0)
        {
            authorized = 1;
            break;
        }
    }

    fclose(file);
    return authorized;
}

int main(void)
{
    char input[MAX_INPUT];
    char *args[MAX_ARGS];
    char *start;
    char *end;
    char *token;

    int count = 0;
    pid_t pid;
    int status;

    printf("PLZ: ");

    if (!fgets(input, sizeof(input), stdin))
    {
        fprintf(stderr, "PLZ Error: Input failed.\n");
        return 1;
    }

    if (!strchr(input, '\n') && !feof(stdin))
    {
        fprintf(stderr, "PLZ Error: Input too long.\n");
        return 1;
    }

    input[strcspn(input, "\r\n")] = '\0';

    start = strchr(input, '(');
    end = strrchr(input, ')');

    if (!start || !end || end <= start)
    {
        fprintf(stderr, "PLZ Error: Expected PLZ(file).\n");
        return 1;
    }

    *end = '\0';
    start++;

    token = strtok(start, " \t");

    if (!token)
    {
        fprintf(stderr, "PLZ Error: No program specified.\n");
        return 1;
    }

    args[count++] = token;

    while ((token = strtok(NULL, " \t")) != NULL)
    {
        if (count >= MAX_ARGS - 1)
        {
            fprintf(stderr, "PLZ Error: Too many arguments.\n");
            return 1;
        }

        args[count++] = token;
    }

    args[count] = NULL;

    if (args[0][0] != '/')
    {
        fprintf(stderr,
                "PLZ Error: Use an absolute executable path.\n");
        return 1;
    }

    if (!IsAuthorized())
    {
        LogEvent("DENIED", args[0]);
        fprintf(stderr,
                "PLZ Error: Your account is not authorized.\n");
        return 1;
    }

    if (geteuid() != 0)
    {
        LogEvent("NOT_ELEVATED", args[0]);
        fprintf(stderr,
                "PLZ Error: Privileged authentication service "
                "is not configured.\n");
        return 1;
    }

    LogEvent("LAUNCH", args[0]);

    pid = fork();

    if (pid < 0)
    {
        perror("PLZ Error: fork failed");
        return 1;
    }

    if (pid == 0)
    {
        execv(args[0], args);

        fprintf(stderr, "PLZ Error: %s\n", strerror(errno));
        _exit(127);
    }

    if (waitpid(pid, &status, 0) < 0)
    {
        perror("PLZ Error: waitpid failed");
        return 1;
    }

    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);

    return 1;
}
