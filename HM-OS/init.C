
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    /* Set initial HM-OS state */
    system("mkdir -p /con");
    system("printf 'HM_OS_BOOTING_UP=1\\nHM_OS_DESKTOP=0\\n' > /con/hm-os.conf");

    /* Start HM-BOOT */
    int ret = system("/HM-OS/HM-OS/BOOT");

    if (ret != 0)
    {
        fprintf(stderr, "HM-BOOT CAN NOT START! This is probably due to a boot problem.\n");
        return 1;
    }

    return 0;
}
