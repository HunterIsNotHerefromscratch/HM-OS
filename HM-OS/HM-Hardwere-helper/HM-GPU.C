
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <limits.h>

#define HM_GPU_MAX_CARDS 4

typedef enum
{
    HM_GPU_UNKNOWN,
    HM_GPU_AMD,
    HM_GPU_INTEL,
    HM_GPU_NVIDIA,
    HM_GPU_MALI,
    HM_GPU_ADRENO,
    HM_GPU_BROADCOM,
    HM_GPU_VIVANTE,
    HM_GPU_ROCKCHIP,
    HM_GPU_VIRTUAL,
    HM_GPU_VMWARE,
    HM_GPU_SIMPLE_DISPLAY
} HM_GPU_Type;

typedef struct
{
    int fd;
    int card_number;

    HM_GPU_Type type;

    char driver[64];
    char device[64];

    int initialized;
} HM_GPU_Device;

static HM_GPU_Device gpu = {
    .fd = -1,
    .card_number = -1,
    .type = HM_GPU_UNKNOWN,
    .initialized = 0
};

/* Read the Linux DRM driver name */
static int HM_GPU_ReadDriver(
    int card,
    char *output,
    size_t output_size)
{
    char path[PATH_MAX];
    char target[PATH_MAX];

    snprintf(
        path,
        sizeof(path),
        "/sys/class/drm/card%d/device/driver",
        card
    );

    ssize_t length = readlink(
        path,
        target,
        sizeof(target) - 1
    );

    if (length < 0)
        return -1;

    target[length] = '\0';

    char *name = strrchr(target, '/');

    if (name != NULL)
        name++;
    else
        name = target;

    if (strlen(name) >= output_size)
        return -1;

    strcpy(output, name);

    return 0;
}

/* Identify the GPU family */
static HM_GPU_Type HM_GPU_Classify(const char *driver)
{
    if (strcmp(driver, "amdgpu") == 0 ||
        strcmp(driver, "radeon") == 0)
        return HM_GPU_AMD;

    if (strcmp(driver, "i915") == 0 ||
        strcmp(driver, "xe") == 0)
        return HM_GPU_INTEL;

    if (strcmp(driver, "nouveau") == 0 ||
        strcmp(driver, "nvidia") == 0)
        return HM_GPU_NVIDIA;

    if (strcmp(driver, "panfrost") == 0 ||
        strcmp(driver, "lima") == 0)
        return HM_GPU_MALI;

    if (strcmp(driver, "msm") == 0)
        return HM_GPU_ADRENO;

    if (strcmp(driver, "vc4") == 0 ||
        strcmp(driver, "v3d") == 0)
        return HM_GPU_BROADCOM;

    if (strcmp(driver, "etnaviv") == 0)
        return HM_GPU_VIVANTE;

    if (strcmp(driver, "rockchip") == 0)
        return HM_GPU_ROCKCHIP;

    if (strcmp(driver, "virtio_gpu") == 0)
        return HM_GPU_VIRTUAL;

    if (strcmp(driver, "vmwgfx") == 0)
        return HM_GPU_VMWARE;

    if (strcmp(driver, "simpledrm") == 0 ||
        strcmp(driver, "simple-framebuffer") == 0)
        return HM_GPU_SIMPLE_DISPLAY;

    return HM_GPU_UNKNOWN;
}

/* Get a readable GPU family name */
static const char *HM_GPU_GetName(HM_GPU_Type type)
{
    switch (type)
    {
        case HM_GPU_AMD:
            return "AMD";

        case HM_GPU_INTEL:
            return "Intel";

        case HM_GPU_NVIDIA:
            return "NVIDIA";

        case HM_GPU_MALI:
            return "ARM Mali";

        case HM_GPU_ADRENO:
            return "Qualcomm Adreno";

        case HM_GPU_BROADCOM:
            return "Broadcom";

        case HM_GPU_VIVANTE:
            return "Vivante";

        case HM_GPU_ROCKCHIP:
            return "Rockchip";

        case HM_GPU_VIRTUAL:
            return "Virtual GPU";

        case HM_GPU_VMWARE:
            return "VMware";

        case HM_GPU_SIMPLE_DISPLAY:
            return "Simple Display";

        default:
            return "Unknown GPU";
    }
}

/* Select the graphics backend */
static int HM_GPU_SelectBackend(void)
{
    switch (gpu.type)
    {
        case HM_GPU_AMD:
            printf("HM-GPU: Selecting AMD graphics route\n");
            break;

        case HM_GPU_INTEL:
            printf("HM-GPU: Selecting Intel graphics route\n");
            break;

        case HM_GPU_NVIDIA:
            printf("HM-GPU: Selecting NVIDIA graphics route\n");
            break;

        case HM_GPU_MALI:
            printf("HM-GPU: Selecting Mali graphics route\n");
            break;

        case HM_GPU_ADRENO:
            printf("HM-GPU: Selecting Adreno graphics route\n");
            break;

        case HM_GPU_BROADCOM:
            printf("HM-GPU: Selecting Broadcom graphics route\n");
            break;

        case HM_GPU_VIVANTE:
            printf("HM-GPU: Selecting Vivante graphics route\n");
            break;

        case HM_GPU_ROCKCHIP:
            printf("HM-GPU: Selecting Rockchip graphics route\n");
            break;

        case HM_GPU_VIRTUAL:
            printf("HM-GPU: Selecting virtual GPU route\n");
            break;

        case HM_GPU_VMWARE:
            printf("HM-GPU: Selecting VMware graphics route\n");
            break;

        case HM_GPU_SIMPLE_DISPLAY:
            printf("HM-GPU: Selecting basic display route\n");
            break;

        default:
            printf("HM-GPU: Selecting generic DRM route\n");
            break;
    }

    return 0;
}

/* Find and initialize a graphics device */
int HM_GPU_Init(void)
{
    if (gpu.initialized)
        return -1;

    printf("HM-GPU: Searching for graphics devices...\n");

    for (int card = 0; card < HM_GPU_MAX_CARDS; card++)
    {
        char driver[64];

        if (HM_GPU_ReadDriver(
            card,
            driver,
            sizeof(driver)
        ) != 0)
        {
            continue;
        }

        char device[64];

        snprintf(
            device,
            sizeof(device),
            "/dev/dri/card%d",
            card
        );

        int fd = open(device, O_RDWR | O_CLOEXEC);

        if (fd < 0)
            continue;

        gpu.fd = fd;
        gpu.card_number = card;
        gpu.type = HM_GPU_Classify(driver);

        snprintf(
            gpu.driver,
            sizeof(gpu.driver),
            "%s",
            driver
        );

        snprintf(
            gpu.device,
            sizeof(gpu.device),
            "%s",
            device
        );

        printf("HM-GPU: Found graphics device\n");
        printf("HM-GPU: GPU family: %s\n",
            HM_GPU_GetName(gpu.type));
        printf("HM-GPU: Driver: %s\n", gpu.driver);
        printf("HM-GPU: Device: %s\n", gpu.device);

        HM_GPU_SelectBackend();

        gpu.initialized = 1;

        printf("HM-GPU: Initialization complete\n");

        return 0;
    }

    printf("HM-GPU: No usable DRM graphics device found\n");

    return -1;
}

/* Get the selected GPU device */
const HM_GPU_Device *HM_GPU_GetDevice(void)
{
    if (!gpu.initialized)
        return NULL;

    return &gpu;
}

/* Shut down HM-GPU */
void HM_GPU_Shutdown(void)
{
    if (!gpu.initialized)
        return;

    close(gpu.fd);

    gpu.fd = -1;
    gpu.card_number = -1;
    gpu.type = HM_GPU_UNKNOWN;

    gpu.driver[0] = '\0';
    gpu.device[0] = '\0';

    gpu.initialized = 0;

    printf("HM-GPU: Shutdown complete\n");
}

