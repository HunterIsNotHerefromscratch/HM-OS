
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUT 8192

int main(void)
{
    char input[MAX_INPUT];
    char *file_start;
    char *file_end;
    char *text_start;
    char *text_end;

    printf("Write: ");

    if (fgets(input, sizeof(input), stdin) == NULL)
    {
        fprintf(stderr, "Write Error: Could not read input.\n");
        return 1;
    }

    input[strcspn(input, "\n")] = '\0';

    file_start = strchr(input, '(');
    file_end = strchr(input, ')');

    if (file_start == NULL || file_end == NULL || file_end <= file_start)
    {
        fprintf(stderr, "Write Error: Expected Write(file) > (text).\n");
        return 1;
    }

    *file_end = '\0';
    file_start++;

    text_start = strchr(file_end + 1, '(');
    text_end = strrchr(file_end + 1, ')');

    if (text_start == NULL || text_end == NULL || text_end <= text_start)
    {
        fprintf(stderr, "Write Error: Missing text parentheses.\n");
        return 1;
    }

    *text_end = '\0';
    text_start++;

    while (*file_start == ' ' || *file_start == '\t')
        file_start++;

    char *file_trim = file_start + strlen(file_start);

    while (file_trim > file_start &&
           (file_trim[-1] == ' ' || file_trim[-1] == '\t'))
        *--file_trim = '\0';

    FILE *file = fopen(file_start, "w");

    if (file == NULL)
    {
        perror("Write Error: Could not open file");
        return 1;
    }

    if (fputs(text_start, file) == EOF)
    {
        fprintf(stderr, "Write Error: Could not write text.\n");
        fclose(file);
        return 1;
    }

    if (fclose(file) != 0)
    {
        perror("Write Error: Could not finish writing file");
        return 1;
    }

    printf("File written successfully.\n");
    return 0;
}
