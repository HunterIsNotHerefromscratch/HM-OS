#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    /* Set initial HM-OS state */
    system("mkdir -p /etc");
    system("printf 'HM_OS_BOOTING_UP=1\\nHM_OS_DESKTOP=0\\n' > /etc/hm-os.conf");

    /* Start HM-BOOT */
    int ret = system("/HM-OS/HM-OS/BOOT");

    if (ret != 0)
    {
        panic(stderr, "HM-BOOT CAN NOT START! This probably is due to a boot problem. you may need to use 3rd party websites (what is not recommended) To Fix this. if you cant fix this, we are so sorry for a brick.\n");
        return 1;
    }

    return 0;
}
