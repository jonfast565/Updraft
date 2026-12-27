/* A stand-in for a vendor's installer: testsetup.exe [/FILE=path] [/CODE=n] [/SLEEP=seconds] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

int main(int argc, char** argv)
{
    int code = 0;

    int i;
    for (i = 1; i < argc; ++i)
    {
        if (!strncmp(argv[i], "/CODE=", 6))
        {
            code = atoi(argv[i] + 6);
        }

        if (!strncmp(argv[i], "/SLEEP=", 7))
        {
            Sleep(1000 * atoi(argv[i] + 7));
        }

        if (strncmp(argv[i], "/FILE=", 6))
        {
            continue;
        }

        FILE* file = fopen(argv[i] + 6, "a");

        if (!file)
        {
            return 90;
        }

        fprintf(file, "installed by testsetup, %d arguments\n", argc - 1);
        fclose(file);
    }

    return code;
}
