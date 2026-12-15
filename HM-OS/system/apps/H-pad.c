
#define _GNU_SOURCE

/*
 * H-Pad
 * HM-OS text editor
 *
 * Build this file with HM-UI.c included from the same directory.
 * Do NOT compile HM-UI.c separately when using this include.
 */

#include "HM-UI.c"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <poll.h>
#include <limits.h>
#include <linux/input.h>

#define PAD_MAX_TEXT 65536
#define PAD_MAX_INPUTS 32
#define PAD_LINE_HEIGHT 22
#define PAD_FONT_SIZE 16

static char document[PAD_MAX_TEXT];
static size_t document_length = 0;
static size_t cursor = 0;

static char filename[PATH_MAX] = "Untitled.txt";

static int window_id = -1;
static int mobile_mode = 0;
static int running = 1;
static int showing_help = 0;
static int ui_ready = 0;

static int shift_down = 0;
static int ctrl_down = 0;

static int input_fds[PAD_MAX_INPUTS];
static int input_count = 0;

/* =========================================================
   ERROR SYSTEM

   Every H-Pad error uses:

   WHAT HAPPENED?
   WHY DID IT HAPPEN?
   HOW CAN I FIX THIS?!
   ========================================================= */

static void pad_error(
    const char *what,
    const char *why,
    const char *fix,
    int error_number)
{
    char full_why[1024];
    char full_fix[1024];

    const char *technical =
        error_number
        ? strerror(error_number)
        : "No operating-system error code was supplied.";

    snprintf(
        full_why,
        sizeof(full_why),
        "WHY DID IT HAPPEN?\n"
        "%s\n\n"
        "Technical details: %s\n"
        "Error number: %d",
        why,
        technical,
        error_number
    );

    snprintf(
        full_fix,
        sizeof(full_fix),
        "HOW CAN I FIX THIS?!\n"
        "%s",
        fix
    );

    /* Always write the complete error to stderr. */

    fprintf(stderr,
        "\n========================================\n"
        "WHAT HAPPENED?\n"
        "%s\n\n"
        "%s\n\n"
        "%s\n"
        "========================================\n\n",
        what,
        full_why,
        full_fix
    );

    /* Show the same information graphically when possible. */

    if (ui_ready)
    {
        char message[1400];

        snprintf(
            message,
            sizeof(message),
            "%s\n\n%s",
            what,
            full_why
        );

        HUI_ShowError(
            "WHAT HAPPENED?",
            message,
            full_fix
        );
    }
}

/* =========================================================
   DOCUMENT MANAGEMENT
   ========================================================= */

static int load_document(void)
{
    FILE *file = fopen(filename, "rb");

    if (!file)
    {
        if (errno == ENOENT)
        {
            document[0] = '\0';
            document_length = 0;
            cursor = 0;
            return 1;
        }

        int saved_errno = errno;

        pad_error(
            "H-Pad couldn't open your document.",
            "The file could not be opened for reading.",
            "Check that the file exists, that its path is correct, "
            "and that you have permission to read it.",
            saved_errno
        );

        return 0;
    }

    size_t amount = fread(
        document,
        1,
        PAD_MAX_TEXT - 1,
        file
    );

    if (ferror(file))
    {
        int saved_errno = errno;
        fclose(file);

        pad_error(
            "H-Pad couldn't read your document.",
            "The operating system reported a problem while reading "
            "the file.",
            "Check the storage device and file permissions. "
            "Try opening the file again.",
            saved_errno
        );

        return 0;
    }

    int extra = fgetc(file);

    if (extra != EOF)
    {
        fclose(file);

        pad_error(
            "Your document is too large for H-Pad.",
            "This version of H-Pad has a document limit of "
            "65,535 bytes.",
            "Use a smaller document or increase PAD_MAX_TEXT "
            "in the source code.",
            0
        );

        return 0;
    }

    if (fclose(file) != 0)
    {
        int saved_errno = errno;

        pad_error(
            "H-Pad couldn't finish reading your document.",
            "The file encountered an error while being closed.",
            "Check your storage device and try opening the file again.",
            saved_errno
        );

        return 0;
    }

    if (memchr(document, '\0', amount) != NULL)
    {
        pad_error(
            "H-Pad found unsupported binary data.",
            "This version of H-Pad is a plain-text editor and "
            "does not support binary documents.",
            "Open a plain-text file instead.",
            0
        );

        return 0;
    }

    document[amount] = '\0';
    document_length = amount;
    cursor = 0;

    return 1;
}

static int save_document(void)
{
    FILE *file = fopen(filename, "wb");

    if (!file)
    {
        int saved_errno = errno;

        pad_error(
            "H-Pad couldn't save your document.",
            "The operating system refused or failed to open "
            "the destination file for writing.",
            "Check whether you have permission to edit this file. "
            "Try saving somewhere else.",
            saved_errno
        );

        return 0;
    }

    size_t written = fwrite(
        document,
        1,
        document_length,
        file
    );

    if (written != document_length)
    {
        int saved_errno = errno;
        fclose(file);

        pad_error(
            "H-Pad couldn't save all of your document.",
            "The write operation stopped before every character "
            "could be saved.",
            "Check available storage space and file permissions. "
            "Try saving to another location.",
            saved_errno
        );

        return 0;
    }

    if (fclose(file) != 0)
    {
        int saved_errno = errno;

        pad_error(
            "H-Pad couldn't finish saving your document.",
            "The file reported an error while being closed.",
            "Check the storage device and try saving again. "
            "Consider saving another copy.",
            saved_errno
        );

        return 0;
    }

    return 1;
}

/* =========================================================
   TEXT EDITING
   ========================================================= */

static void insert_character(char character)
{
    if (document_length >= PAD_MAX_TEXT - 1)
    {
        pad_error(
            "H-Pad couldn't insert another character.",
            "The document has reached its maximum size.",
            "Delete some text or increase PAD_MAX_TEXT "
            "in the source code.",
            0
        );

        return;
    }

    memmove(
        document + cursor + 1,
        document + cursor,
        document_length - cursor + 1
    );

    document[cursor] = character;

    cursor++;
    document_length++;
}

static void delete_previous(void)
{
    if (cursor == 0)
        return;

    memmove(
        document + cursor - 1,
        document + cursor,
        document_length - cursor + 1
    );

    cursor--;
    document_length--;
}

static void delete_next(void)
{
    if (cursor >= document_length)
        return;

    memmove(
        document + cursor,
        document + cursor + 1,
        document_length - cursor
    );

    document_length--;
}

static size_t line_start(size_t position)
{
    while (position > 0 &&
           document[position - 1] != '\n')
    {
        position--;
    }

    return position;
}

static size_t line_end(size_t position)
{
    while (position < document_length &&
           document[position] != '\n')
    {
        position++;
    }

    return position;
}

static void move_up(void)
{
    size_t start = line_start(cursor);

    if (start == 0)
        return;

    size_t column = cursor - start;
    size_t previous_end = start - 1;
    size_t previous_start = line_start(previous_end);
    size_t previous_length = previous_end - previous_start;

    if (column > previous_length)
        column = previous_length;

    cursor = previous_start + column;
}

static void move_down(void)
{
    size_t start = line_start(cursor);
    size_t end = line_end(cursor);

    if (end >= document_length)
        return;

    size_t column = cursor - start;
    size_t next_start = end + 1;
    size_t next_end = line_end(next_start);
    size_t next_length = next_end - next_start;

    if (column > next_length)
        column = next_length;

    cursor = next_start + column;
}

/* =========================================================
   KEYBOARD INPUT
   ========================================================= */

static int open_input_devices(void)
{
    DIR *directory = opendir("/dev/input");

    if (!directory)
    {
        int saved_errno = errno;

        pad_error(
            "H-Pad couldn't access the input devices.",
            "The /dev/input directory could not be opened.",
            "Check that the input subsystem is running and that "
            "H-Pad has permission to access input devices.",
            saved_errno
        );

        return 0;
    }

    struct dirent *entry;

    while ((entry = readdir(directory)) != NULL)
    {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;

        if (input_count >= PAD_MAX_INPUTS)
            break;

        char path[PATH_MAX];

        snprintf(
            path,
            sizeof(path),
            "/dev/input/%s",
            entry->d_name
        );

        int fd = open(path, O_RDONLY | O_NONBLOCK);

        if (fd >= 0)
            input_fds[input_count++] = fd;
    }

    closedir(directory);

    if (input_count == 0)
    {
        pad_error(
            "H-Pad couldn't find an input device.",
            "No /dev/input/event* device could be opened.",
            "Connect or enable a keyboard and check the device "
            "permissions. Then restart H-Pad.",
            errno
        );

        return 0;
    }

    return 1;
}

static char key_to_character(unsigned short code, int shift)
{
    if (code >= KEY_A && code <= KEY_Z)
    {
        char c = 'a' + (code - KEY_A);
        return shift ? c - 32 : c;
    }

    if (code >= KEY_1 && code <= KEY_9)
    {
        static const char normal[] = "123456789";
        static const char shifted[] = "!@#$%^&*(";

        int index = code - KEY_1;

        return shift ? shifted[index] : normal[index];
    }

    if (code == KEY_0)
        return shift ? ')' : '0';

    switch (code)
    {
        case KEY_SPACE: return ' ';
        case KEY_ENTER: return '\n';
        case KEY_TAB: return '\t';

        case KEY_MINUS: return shift ? '_' : '-';
        case KEY_EQUAL: return shift ? '+' : '=';
        case KEY_LEFTBRACE: return shift ? '{' : '[';
        case KEY_RIGHTBRACE: return shift ? '}' : ']';
        case KEY_BACKSLASH: return shift ? '|' : '\\';
        case KEY_SEMICOLON: return shift ? ':' : ';';
        case KEY_APOSTROPHE: return shift ? '"' : '\'';
        case KEY_GRAVE: return shift ? '~' : '`';
        case KEY_COMMA: return shift ? '<' : ',';
        case KEY_DOT: return shift ? '>' : '.';
        case KEY_SLASH: return shift ? '?' : '/';

        default:
            return 0;
    }
}

static void handle_key(unsigned short code, int value)
{
    if (value == 0)
    {
        if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT)
            shift_down = 0;

        if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL)
            ctrl_down = 0;

        return;
    }

    if (value != 1 && value != 2)
        return;

    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT)
    {
        shift_down = 1;
        return;
    }

    if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL)
    {
        ctrl_down = 1;
        return;
    }

    if (HUI_HideError(), 0)
        return;

    if (showing_help)
    {
        if (code == KEY_F1 || code == KEY_ESC || code == KEY_ENTER)
            showing_help = 0;

        return;
    }

    if (code == KEY_F1)
    {
        showing_help = 1;
        return;
    }

    if (ctrl_down && code == KEY_S)
    {
        save_document();
        return;
    }

    if (ctrl_down && code == KEY_Q)
    {
        running = 0;
        return;
    }

    switch (code)
    {
        case KEY_LEFT:
            if (cursor > 0) cursor--;
            return;

        case KEY_RIGHT:
            if (cursor < document_length) cursor++;
            return;

        case KEY_UP:
            move_up();
            return;

        case KEY_DOWN:
            move_down();
            return;

        case KEY_HOME:
            cursor = line_start(cursor);
            return;

        case KEY_END:
            cursor = line_end(cursor);
            return;

        case KEY_BACKSPACE:
            delete_previous();
            return;

        case KEY_DELETE:
            delete_next();
            return;

        case KEY_ESC:
            return;

        default:
            break;
    }

    char character = key_to_character(code, shift_down);

    if (character)
        insert_character(character);
}

static void read_keyboard(void)
{
    struct pollfd descriptors[PAD_MAX_INPUTS];

    for (int i = 0; i < input_count; i++)
    {
        descriptors[i].fd = input_fds[i];
        descriptors[i].events = POLLIN;
        descriptors[i].revents = 0;
    }

    int result = poll(
        descriptors,
        input_count,
        16
    );

    if (result < 0)
    {
        if (errno == EINTR)
            return;

        int saved_errno = errno;

        pad_error(
            "H-Pad couldn't check keyboard input.",
            "The operating system reported a polling error.",
            "Check the input devices and restart H-Pad.",
            saved_errno
        );

        return;
    }

    for (int i = 0; i < input_count; i++)
    {
        if (!(descriptors[i].revents & POLLIN))
            continue;

        struct input_event event;

        while (read(
            descriptors[i].fd,
            &event,
            sizeof(event)
        ) == sizeof(event))
        {
            if (event.type == EV_KEY)
                handle_key(event.code, event.value);
        }
    }
}

/* =========================================================
   GRAPHICAL INTERFACE
   ========================================================= */

static void draw_text(
    int x,
    int y,
    const char *text,
    unsigned int size)
{
    HUI_DrawTextSized(x, y, text, size);
}

static void draw_editor(void)
{
    int screen_width = HUI_GetWidth();
    int screen_height = HUI_GetHeight();

    HUI_Clear(24, 25, 32);

    /* Draw the desktop window system first. */

    HUI_Render();

    int left;
    int top;
    int usable_width;
    int usable_height;

    if (mobile_mode)
    {
        left = 24;
        top = 35;
        usable_width = screen_width - 48;
        usable_height = screen_height - 80;
    }
    else
    {
        left = 80;
        top = 115;
        usable_width = screen_width - 160;
        usable_height = screen_height - 180;
    }

    if (usable_width < 100 || usable_height < 100)
        return;

    HUI_SetColor(235, 237, 245);

    draw_text(
        left,
        top,
        "H-Pad",
        23
    );

    HUI_SetColor(150, 155, 170);

    draw_text(
        left,
        top + 28,
        filename,
        13
    );

    HUI_SetColor(100, 150, 255);

    draw_text(
        left,
        top + 55,
        "FILE     EDIT     [F1 HELP]     CTRL+S SAVE",
        12
    );

    HUI_SetColor(75, 80, 95);

    HUI_DrawShape(
        HUI_RECTANGLE,
        left,
        top + 78,
        usable_width,
        1
    );

    if (showing_help)
    {
        HUI_SetColor(245, 245, 250);

        draw_text(left, top + 110, "H-PAD HELP", 21);

        HUI_SetColor(185, 190, 205);

        draw_text(left, top + 150, "Arrow keys: Move the cursor", 15);
        draw_text(left, top + 180, "Home: Start of line", 15);
        draw_text(left, top + 210, "End: End of line", 15);
        draw_text(left, top + 240, "Backspace: Delete previous character", 15);
        draw_text(left, top + 270, "Delete: Delete next character", 15);
        draw_text(left, top + 300, "Ctrl+S: Save document", 15);
        draw_text(left, top + 330, "Ctrl+Q: Quit H-Pad", 15);
        draw_text(left, top + 360, "F1, ESC or ENTER: Close Help", 15);

        HUI_SetColor(100, 150, 255);

        draw_text(left, top + 410, "Press F1 to return to your document.", 14);

        return;
    }

    HUI_SetColor(225, 228, 238);

    int x = left;
    int y = top + 110;
    int line_number = 1;

    size_t position = 0;

    while (position <= document_length &&
           y < top + usable_height - PAD_LINE_HEIGHT)
    {
        size_t end = line_end(position);
        char line[512];

        size_t length = end - position;

        if (length > sizeof(line) - 2)
            length = sizeof(line) - 2;

        memcpy(line, document + position, length);
        line[length] = '\0';

        size_t cursor_line_start = line_start(cursor);

        if (cursor >= position &&
            cursor <= end &&
            cursor_line_start == position)
        {
            size_t column = cursor - position;

            if (column <= length)
            {
                memmove(
                    line + column + 1,
                    line + column,
                    length - column + 1
                );

                line[column] = '|';
            }
        }

        HUI_SetColor(115, 120, 140);

        char number[16];

        snprintf(
            number,
            sizeof(number),
            "%d",
            line_number
        );

        draw_text(
            left,
            y,
            number,
            13
        );

        HUI_SetColor(225, 228, 238);

        draw_text(
            left + 42,
            y,
            line,
            PAD_FONT_SIZE
        );

        if (end >= document_length)
            break;

        position = end + 1;
        y += PAD_LINE_HEIGHT;
        line_number++;
    }

    HUI_SetColor(120, 130, 150);

    draw_text(
        left,
        screen_height - 30,
        "F1 HELP    CTRL+S SAVE    CTRL+Q QUIT",
        12
    );
}

/* =========================================================
   STARTUP
   ========================================================= */

static int initialize_interface(void)
{
    HUI_Result result = HUI_Init(HUI_PLATFORM_AUTO);

    if (result != HUI_OK)
    {
        pad_error(
            "H-Pad couldn't initialize HM-UI.",
            "HM-UI returned an error while initializing the display.",
            "Check the framebuffer, graphics driver, platform "
            "configuration, and HM-UI requirements.",
            0
        );

        return 0;
    }

    ui_ready = 1;

    HUI_Platform platform = HUI_GetPlatform();

    if (platform == HUI_PLATFORM_MOBILE)
    {
        mobile_mode = 1;

        result = HUI_FullscreenStart("H-Pad");

        if (result != HUI_OK)
        {
            pad_error(
                "H-Pad couldn't enter fullscreen mode.",
                "HM-UI refused or failed to start the mobile "
                "fullscreen interface.",
                "Check that HM-UI is running in mobile mode "
                "and supports fullscreen applications.",
                0
            );

            return 0;
        }
    }
    else
    {
        mobile_mode = 0;

        window_id = HUI_WindowCreate(
            "H-Pad",
            50,
            50,
            HUI_GetWidth() - 100,
            HUI_GetHeight() - 100
        );

        if (window_id < 0)
        {
            pad_error(
                "H-Pad couldn't create its desktop window.",
                "HM-UI failed to create a window for the editor.",
                "Check the display dimensions and available "
                "window capacity.",
                0
            );

            return 0;
        }
    }

    return 1;
}

/* =========================================================
   MAIN
   ========================================================= */

int main(int argc, char **argv)
{
    if (argc > 1)
    {
        if (strlen(argv[1]) >= sizeof(filename))
        {
            pad_error(
                "The filename is too long.",
                "The supplied filename exceeds H-Pad's path limit.",
                "Use a shorter filename or path.",
                0
            );

            return 1;
        }

        strcpy(filename, argv[1]);
    }

    if (!initialize_interface())
    {
        HUI_Shutdown();
        return 1;
    }

    if (!load_document())
    {
        HUI_Shutdown();
        return 1;
    }

    if (!open_input_devices())
    {
        HUI_Shutdown();
        return 1;
    }

    while (running)
    {
        read_keyboard();
        draw_editor();
    }

    /* Close input devices. */

    for (int i = 0; i < input_count; i++)
        close(input_fds[i]);

    HUI_Shutdown();

    return 0;
}
