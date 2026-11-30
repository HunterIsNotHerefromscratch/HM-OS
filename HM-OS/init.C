//This part of the OS is licnessed under the MIT license. learn more at https://mit-license.org/

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <signal.h>
#include <dirent.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

/* HM-OS paths */

#define CONFIG_DIR "/con"
#define CONFIG_FILE "/con/hm-os.conf"
#define BOOT_PATH "/HM-OS/HM-OS/BOOT"
#define INPUT_DIR "/dev/input"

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

/* Check whether a key exists in an input device's key bitmap */

static int HM_HasKey(
    const unsigned long *keys,
    unsigned int key)
{
    unsigned int bits_per_word =
        sizeof(unsigned long) * 8;

    return !!(
        keys[key / bits_per_word] &
        (1UL << (key % bits_per_word))
    );
}

/* Detect a keyboard */

int HM_DetectKeyboard(void)
{
    DIR *directory = opendir(INPUT_DIR);

    if (!directory)
    {
        fprintf(stderr,
            "HM-INIT: Cannot access %s: %s\n",
            INPUT_DIR,
            strerror(errno));

        return -1;
    }

    struct dirent *entry;

    while ((entry = readdir(directory)) != NULL)
    {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;

        char path[256];

        snprintf(
            path,
            sizeof(path),
            "%s/%s",
            INPUT_DIR,
            entry->d_name
        );

        int fd = open(path, O_RDONLY | O_NONBLOCK);

        if (fd < 0)
            continue;

        #define HM_KEY_WORDS \
            ((KEY_MAX + 1 + sizeof(unsigned long) * 8 - 1) / \
             (sizeof(unsigned long) * 8))

        unsigned long keys[HM_KEY_WORDS] = {0};

        int result = ioctl(
            fd,
            EVIOCGBIT(EV_KEY, sizeof(keys)),
            keys
        );

        close(fd);

        if (result < 0)
            continue;

        if (HM_HasKey(keys, KEY_A) &&
            HM_HasKey(keys, KEY_ENTER) &&
            HM_HasKey(keys, KEY_SPACE))
        {
            closedir(directory);

            printf("HM-INIT: Keyboard detected.\n");

            return 1;
        }
    }

    closedir(directory);

    printf("HM-INIT: No keyboard detected.\n");

    return 0;
}

/* Create /con if it does not exist */

int setup_configuration_directory(void)
{
    if (mkdir(CONFIG_DIR, 0755) < 0)
    {
        if (errno != EEXIST)
        {
            fprintf(stderr,
                "HM-INIT: Cannot create /con: %s\n",
                strerror(errno));

            return -1;
        }
    }

    struct stat info;

    if (stat(CONFIG_DIR, &info) < 0)
    {
        perror("HM-INIT: Cannot inspect /con");
        return -1;
    }

    if (!S_ISDIR(info.st_mode))
    {
        fprintf(stderr,
            "HM-INIT: /con exists but is not a directory! please report this as a bug.\n");

        return -1;
    }

    return 0;
}

/* Create HM-OS configuration */

int setup_configuration(void)
{
    if (setup_configuration_directory() != 0)
        return -1;

    int keyboard = HM_DetectKeyboard();

    if (keyboard < 0)
    {
        fprintf(stderr,
            "HM-INIT: Platform detection failed.\n");

        return -1;
    }

    const char *platform =
        keyboard ? "DESKTOP" : "MOBILE";

    int desktop = keyboard ? 1 : 0;
    int mobile = keyboard ? 0 : 1;

    FILE *file = fopen(CONFIG_FILE, "w");

    if (file == NULL)
    {
        fprintf(stderr,
            "HM-INIT: Cannot create configuration: %s\n",
            strerror(errno));

        return -1;
    }

    fprintf(file,
        "HM_OS_BOOTING_UP=1\n"
        "HM_OS_PLATFORM=%s\n"
        "HM_OS_DESKTOP=%d\n"
        "HM_OS_MOBILE=%d\n",
        platform,
        desktop,
        mobile
    );

    if (fclose(file) != 0)
    {
        perror("HM-INIT: Cannot finish configuration");
        return -1;
    }

    printf("HM-INIT: Platform: %s\n", platform);
    printf("HM-INIT: Configuration created at %s\n",
        CONFIG_FILE);

    return 0;
}

/* Start HM-BOOT */

pid_t start_boot(void)
{
    pid_t pid = fork();

    if (pid < 0)
    {
        fprintf(stderr,
            "HM-INIT: Could not create HM-BOOT process!\n");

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

    printf("HM-INIT: HM-BOOT started. PID: %ld\n",
        (long)pid);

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

    if (sigaction(SIGCHLD, &action, NULL) < 0)
    {
        perror("HM-INIT: Cannot configure SIGCHLD");
        while (1)
            pause();
    }

    if (sigprocmask(SIG_BLOCK, &child_set, &old_set) < 0)
    {
        perror("HM-INIT: Cannot block SIGCHLD");
        while (1)
            pause();
    }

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
            {
                fprintf(stderr,
                    "HM-INIT: waitpid failed: %s\n",
                    strerror(errno));
            }

            break;
        }

        /* Wait for a child process notification */

        sigsuspend(&old_set);
    }
}

/* HM-INIT entry point */

int main(void)
{
    setup_console();

    printf("HM-INIT: Starting HM-OS initialization.\n");

    /* Prepare configuration and detect platform */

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
