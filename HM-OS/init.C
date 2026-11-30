//This part of the OS is licnessed under the MIT license. learn more at https://mit-license.org/
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

/* HM-OS paths */
#define CONFIG_DIR  "/con"
#define CONFIG_FILE "/con/hm-os.conf"
#define BOOT_PATH   "/HM-OS/HM-OS/BOOT"

/* Handle child process notifications */
void child_signal(int signal_number)
{
    (void)signal_number;
}

/* Connect standard input/output/error to the console */
void setup_console(void)
{
    int console = open("/dev/console", O_RDWR);

    if (console < 0)
        return;

    dup2(console, STDIN_FILENO);
    dup2(console, STDOUT_FILENO);
    dup2(console, STDERR_FILENO);

    if (console > STDERR_FILENO)
        close(console);
}

/* Create HM-OS configuration */
int setup_configuration(void)
{
    if (mkdir(CONFIG_DIR, 0755) < 0 && errno != EEXIST)
        return -1;

    FILE *file = fopen(CONFIG_FILE, "w");

    if (file == NULL)
        return -1;

    fprintf(file,
        "HM_OS_BOOTING_UP=1\n"
        "HM_OS_DESKTOP=0\n"
    );

    if (fclose(file) != 0)
        return -1;

    return 0;
}

/* Start HM-BOOT */
pid_t start_boot(void)
{
    pid_t pid = fork();

    if (pid < 0)
    {
        fprintf(stderr, "HM-INIT: Could not create HM-BOOT process!\n");
        return -1;
    }

    if (pid == 0)
    {
        execl(BOOT_PATH, "BOOT", (char *)NULL);

        fprintf(stderr,
            "HM-INIT: Could not execute HM-BOOT: %s\n",
            strerror(errno));

        _exit(127);
    }

    printf("HM-INIT: HM-BOOT started. PID: %ld\n", (long)pid);

    return pid;
}

/* Reap finished child processes */
void manage_processes(void)
{
    sigset_t child_set;
    sigset_t old_set;

    sigemptyset(&child_set);
    sigaddset(&child_set, SIGCHLD);

    struct sigaction action;
    memset(&action, 0, sizeof(action));

    action.sa_handler = child_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_NOCLDSTOP;

    sigaction(SIGCHLD, &action, NULL);

    sigprocmask(SIG_BLOCK, &child_set, &old_set);

    printf("HM-INIT: Process management active.\n");

    while (1)
    {
        int status;
        pid_t pid;

        /* Reap every finished child */
        while (1)
        {
            pid = waitpid(-1, &status, WNOHANG);

            if (pid > 0)
            {
                if (WIFEXITED(status))
                {
                    printf(
                        "HM-INIT: Process %ld exited with code %d.\n",
                        (long)pid,
                        WEXITSTATUS(status)
                    );
                }
                else if (WIFSIGNALED(status))
                {
                    printf(
                        "HM-INIT: Process %ld terminated by signal %d.\n",
                        (long)pid,
                        WTERMSIG(status)
                    );
                }

                continue;
            }

            if (pid < 0 && errno == EINTR)
                continue;

            if (pid < 0 && errno != ECHILD)
                fprintf(stderr, "HM-INIT: waitpid failed: %s\n",
                        strerror(errno));

            break;
        }

        /* Sleep until a child process changes state */
        sigsuspend(&old_set);
    }
}

int main(void)
{
    setup_console();

    printf("HM-INIT: Starting HM-OS initialization.\n");

    /* Prepare configuration */
    if (setup_configuration() != 0)
    {
        fprintf(stderr,
            "HM-INIT: FAILED TO CREATE HM-OS CONFIGURATION!\n");

        while (1)
            sleep(60);
    }

    printf("HM-INIT: Configuration initialized.\n");

    /* Start HM-BOOT */
    if (start_boot() < 0)
    {
        fprintf(stderr,
            "HM-INIT: HM-BOOT CAN NOT START! Boot failure.\n");

        while (1)
            sleep(60);
    }

    /* Become the process manager */
    manage_processes();

    return 0;
}
