
#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sodium.h>

#define USER_FILE "/con/user.conf"
#define DEV_FILE  "/con/dev.conf"
#define PIN_FILE  "/HM-OS/system/security/pin.dat"

#define USER_MAX 64
#define PIN_MAX  32
#define PIN_MIN  4

#define PIN_RECORD_SIZE \
    (8 + 4 + crypto_pwhash_SALTBYTES + crypto_pwhash_BYTES)

static int WriteAll(int fd, const void *data, size_t size)
{
    const unsigned char *p = data;

    while (size > 0)
    {
        ssize_t n = write(fd, p, size);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return -1;
        }

        p += n;
        size -= (size_t)n;
    }

    return 0;
}

static int EnsureDirectory(const char *path, mode_t mode)
{
    struct stat st;

    if (mkdir(path, mode) < 0 && errno != EEXIST)
    {
        perror(path);
        return -1;
    }

    if (lstat(path, &st) < 0)
    {
        perror(path);
        return -1;
    }

    if (!S_ISDIR(st.st_mode) || st.st_uid != 0)
    {
        fprintf(stderr,
                "HM-OOBE: Unsafe directory: %s\n", path);
        return -1;
    }

    if (chmod(path, mode) < 0)
    {
        perror("chmod");
        return -1;
    }

    return 0;
}

/* Write a file using a temporary file and atomic rename. */
static int AtomicWrite(const char *path,
                       const void *data,
                       size_t size,
                       mode_t mode)
{
    char temp[512];

    if (snprintf(temp, sizeof(temp),
                 "%s.tmp.XXXXXX", path) >= (int)sizeof(temp))
    {
        fprintf(stderr, "HM-OOBE: Path too long.\n");
        return -1;
    }

    int fd = mkstemp(temp);

    if (fd < 0)
    {
        perror("mkstemp");
        return -1;
    }

    int result = -1;

    if (fchmod(fd, mode) < 0)
    {
        perror("fchmod");
        goto cleanup;
    }

    if (WriteAll(fd, data, size) < 0)
    {
        perror("write");
        goto cleanup;
    }

    if (fsync(fd) < 0)
    {
        perror("fsync");
        goto cleanup;
    }

    if (close(fd) < 0)
    {
        fd = -1;
        perror("close");
        goto cleanup;
    }

    fd = -1;

    if (rename(temp, path) < 0)
    {
        perror("rename");
        goto cleanup;
    }

    result = 0;

cleanup:
    if (fd >= 0)
        close(fd);

    if (result != 0)
        unlink(temp);

    return result;
}

static int ReadLine(const char *prompt,
                    char *buffer,
                    size_t size)
{
    printf("%s", prompt);
    fflush(stdout);

    if (!fgets(buffer, (int)size, stdin))
        return -1;

    size_t len = strlen(buffer);

    if (len > 0 && buffer[len - 1] == '\n')
    {
        buffer[len - 1] = '\0';
        return 0;
    }

    int c;

    while ((c = getchar()) != '\n' && c != EOF)
        ;

    fprintf(stderr, "HM-OOBE: Input too long.\n");
    return -1;
}

static int ValidUsername(const char *name)
{
    size_t len = strlen(name);

    if (len == 0 || len >= USER_MAX)
        return 0;

    for (size_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)name[i];

        if (!isalnum(c) && c != '_' && c != '-')
            return 0;
    }

    return 1;
}

/* Read a PIN without displaying its characters. */
static int ReadPIN(const char *prompt, char *pin, size_t size)
{
    struct termios old_term;
    struct termios new_term;

    if (!isatty(STDIN_FILENO))
    {
        fprintf(stderr, "HM-OOBE: PIN input needs a terminal.\n");
        return -1;
    }

    if (tcgetattr(STDIN_FILENO, &old_term) < 0)
    {
        perror("tcgetattr");
        return -1;
    }

    new_term = old_term;
    new_term.c_lflag &= (tcflag_t)~ECHO;

    printf("%s", prompt);
    fflush(stdout);

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &new_term) < 0)
    {
        perror("tcsetattr");
        return -1;
    }

    size_t len = 0;
    int invalid = 0;

    for (;;)
    {
        char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);

        if (n <= 0)
        {
            invalid = 1;
            break;
        }

        if (c == '\n' || c == '\r')
            break;

        if (c == 127 || c == '\b')
        {
            if (len > 0)
                len--;

            continue;
        }

        if (len + 1 >= size)
        {
            invalid = 1;
            continue;
        }

        if (c < '0' || c > '9')
        {
            invalid = 1;
            continue;
        }

        pin[len++] = c;
    }

    pin[len] = '\0';

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &old_term) < 0)
    {
        perror("restore terminal");
        return -1;
    }

    printf("\n");

    if (invalid || len < PIN_MIN)
    {
        sodium_memzero(pin, size);
        fprintf(stderr,
                "HM-OOBE: PIN must contain 4 to 32 digits.\n");
        return -1;
    }

    return 0;
}

static int AskDeveloper(void)
{
    char answer[16];

    for (;;)
    {
        if (ReadLine("3. ARE YOU DEV? (yes/no): ",
                     answer, sizeof(answer)) < 0)
            return -1;

        if (strcasecmp(answer, "yes") == 0 ||
            strcasecmp(answer, "y") == 0)
            return 1;

        if (strcasecmp(answer, "no") == 0 ||
            strcasecmp(answer, "n") == 0)
            return 0;

        printf("Please answer yes or no.\n");
    }
}

static void StoreVersion(unsigned char *p, uint32_t value)
{
    p[0] = (unsigned char)(value);
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

/* Create a binary PIN record using Argon2id. */
static int CreatePINRecord(const char *pin)
{
    unsigned char record[PIN_RECORD_SIZE];

    memset(record, 0, sizeof(record));

    /* File signature. */
    memcpy(record, "HMPIN01", 7);

    /* Record format version. */
    StoreVersion(record + 8, 1);

    unsigned char *salt = record + 12;
    unsigned char *hash = salt + crypto_pwhash_SALTBYTES;

    randombytes_buf(salt, crypto_pwhash_SALTBYTES);

    if (crypto_pwhash(
            hash,
            crypto_pwhash_BYTES,
            pin,
            strlen(pin),
            salt,
            crypto_pwhash_OPSLIMIT_INTERACTIVE,
            crypto_pwhash_MEMLIMIT_INTERACTIVE,
            crypto_pwhash_ALG_ARGON2ID13) != 0)
    {
        fprintf(stderr, "HM-OOBE: PIN hashing failed.\n");
        sodium_memzero(record, sizeof(record));
        return -1;
    }

    int result = AtomicWrite(
        PIN_FILE, record, sizeof(record), 0600);

    sodium_memzero(record, sizeof(record));

    return result;
}

int main(void)
{
    char username[USER_MAX];
    char pin1[PIN_MAX + 1];
    char pin2[PIN_MAX + 1];

    printf("\n");
    printf("================================\n");
    printf("       WELCOME TO HM-OS!\n");
    printf("================================\n\n");

    /* This initial version expects root privileges. */
    if (geteuid() != 0)
    {
        fprintf(stderr,
                "HM-OOBE must run with system privileges.\n");
        return 1;
    }

    if (sodium_init() < 0)
    {
        fprintf(stderr, "HM-OOBE: Security initialization failed.\n");
        return 1;
    }

    /* Do not silently overwrite an existing PIN. */
    struct stat pin_stat;

    if (lstat(PIN_FILE, &pin_stat) == 0)
    {
        fprintf(stderr,
                "HM-OOBE: A PIN record already exists.\n");
        return 1;
    }

    if (errno != ENOENT)
    {
        perror("Checking PIN record");
        return 1;
    }

    /* Prepare the directories. */
    if (EnsureDirectory("/con", 0755) < 0 ||
        EnsureDirectory("/HM-OS/system", 0755) < 0 ||
        EnsureDirectory("/HM-OS/system/security", 0700) < 0)
    {
        return 1;
    }

    /* STEP 1: Username */
    printf("1. Username please!\n");

    for (;;)
    {
        if (ReadLine("Username: ",
                     username, sizeof(username)) < 0)
            continue;

        if (ValidUsername(username))
            break;

        printf("Use letters, numbers, underscores, or hyphens.\n");
    }

    /* STEP 2: PIN */
    printf("\n2. WHACHA PIN GONNA BE?\n");

    for (;;)
    {
        if (ReadPIN("New PIN: ", pin1, sizeof(pin1)) < 0)
            continue;

        if (ReadPIN("Confirm PIN: ", pin2, sizeof(pin2)) < 0)
        {
            sodium_memzero(pin1, sizeof(pin1));
            continue;
        }

        if (sodium_memcmp(pin1, pin2, strlen(pin1) + 1) == 0)
            break;

        printf("Those PINs don't match. Try again.\n");

        sodium_memzero(pin1, sizeof(pin1));
        sodium_memzero(pin2, sizeof(pin2));
    }

    /* STEP 3: Developer status */
    printf("\n");
    int developer = AskDeveloper();

    if (developer < 0)
    {
        sodium_memzero(pin1, sizeof(pin1));
        sodium_memzero(pin2, sizeof(pin2));
        return 1;
    }

    /* Save username. */
    char user_data[USER_MAX + 16];

    int user_len = snprintf(
        user_data, sizeof(user_data),
        "USERNAME=\"%s\"\n", username);

    if (user_len < 0 ||
        AtomicWrite(USER_FILE, user_data,
                    (size_t)user_len, 0644) < 0)
    {
        fprintf(stderr, "HM-OOBE: Could not save username.\n");
        goto failure;
    }

    /* Save developer setting. */
    const char *dev_data = developer
        ? "HM_OS_DEV=1\n"
        : "HM_OS_DEV=0\n";

    if (AtomicWrite(DEV_FILE, dev_data,
                    strlen(dev_data), 0644) < 0)
    {
        fprintf(stderr, "HM-OOBE: Could not save developer setting.\n");
        goto failure;
    }

    /* Save protected PIN record. */
    if (CreatePINRecord(pin1) < 0)
    {
        fprintf(stderr, "HM-OOBE: Could not save PIN.\n");
        goto failure;
    }

    sodium_memzero(pin1, sizeof(pin1));
    sodium_memzero(pin2, sizeof(pin2));

    printf("\n================================\n");
    printf("       All set. Have fun!\n");
    printf("================================\n\n");

    return 0;

failure:
    sodium_memzero(pin1, sizeof(pin1));
    sodium_memzero(pin2, sizeof(pin2));
    return 1;
}
