// Single-owner Vulkan 1.3 hardware leaf. Only copied descriptors survive calls.
#define _GNU_SOURCE
#include "bleed_renderer_abi.h"
#include <vulkan/vulkan.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

// glslc -O --target-env=vulkan1.3 -fshader-stage={vert,frag} - -o -
/* vert
#version 450
layout(push_constant) uniform Push { vec4 bounds, uv, tint; int mode; } p;
layout(location=0) out vec2 texcoord;
void main() {
    vec2 v = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    gl_Position = vec4(p.bounds.xy + v * p.bounds.zw, 0, 1);
    texcoord = p.uv.xy + v * p.uv.zw;
}
*/
/* frag
#version 450
layout(push_constant) uniform Push { vec4 bounds, uv, tint; int mode; } p;
layout(binding=0) uniform sampler2D image;
layout(location=0) in vec2 texcoord;
layout(location=0) out vec4 color;
void main() {
    color = p.tint;
    if (p.mode == 1) color *= texture(image, texcoord);
    if (p.mode == 2) color.a *= texture(image, texcoord).r;
}
*/
static const uint32_t vert[] = {
    0x07230203,0x00010600,0x000d000b,0x0000003c,0x00000000,0x00020011,0x00000001,0x0006000b,
    0x00000001,0x4c534c47,0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,
    0x0009000f,0x00000000,0x00000004,0x6e69616d,0x00000000,0x0000000c,0x0000001b,0x0000001f,
    0x00000032,0x00040047,0x0000000c,0x0000000b,0x0000002a,0x00030047,0x00000019,0x00000002,
    0x00050048,0x00000019,0x00000000,0x0000000b,0x00000000,0x00050048,0x00000019,0x00000001,
    0x0000000b,0x00000001,0x00050048,0x00000019,0x00000002,0x0000000b,0x00000003,0x00050048,
    0x00000019,0x00000003,0x0000000b,0x00000004,0x00030047,0x0000001d,0x00000002,0x00050048,
    0x0000001d,0x00000000,0x00000023,0x00000000,0x00050048,0x0000001d,0x00000001,0x00000023,
    0x00000010,0x00050048,0x0000001d,0x00000002,0x00000023,0x00000020,0x00050048,0x0000001d,
    0x00000003,0x00000023,0x00000030,0x00040047,0x00000032,0x0000001e,0x00000000,0x00020013,
    0x00000002,0x00030021,0x00000003,0x00000002,0x00030016,0x00000006,0x00000020,0x00040017,
    0x00000007,0x00000006,0x00000002,0x00040015,0x0000000a,0x00000020,0x00000001,0x00040020,
    0x0000000b,0x00000001,0x0000000a,0x0004003b,0x0000000b,0x0000000c,0x00000001,0x0004002b,
    0x0000000a,0x0000000e,0x00000001,0x00040017,0x00000015,0x00000006,0x00000004,0x00040015,
    0x00000016,0x00000020,0x00000000,0x0004002b,0x00000016,0x00000017,0x00000001,0x0004001c,
    0x00000018,0x00000006,0x00000017,0x0006001e,0x00000019,0x00000015,0x00000006,0x00000018,
    0x00000018,0x00040020,0x0000001a,0x00000003,0x00000019,0x0004003b,0x0000001a,0x0000001b,
    0x00000003,0x0004002b,0x0000000a,0x0000001c,0x00000000,0x0006001e,0x0000001d,0x00000015,
    0x00000015,0x00000015,0x0000000a,0x00040020,0x0000001e,0x00000009,0x0000001d,0x0004003b,
    0x0000001e,0x0000001f,0x00000009,0x00040020,0x00000020,0x00000009,0x00000015,0x0004002b,
    0x00000006,0x0000002a,0x00000000,0x0004002b,0x00000006,0x0000002b,0x3f800000,0x00040020,
    0x0000002f,0x00000003,0x00000015,0x00040020,0x00000031,0x00000003,0x00000007,0x0004003b,
    0x00000031,0x00000032,0x00000003,0x00050036,0x00000002,0x00000004,0x00000000,0x00000003,
    0x000200f8,0x00000005,0x0004003d,0x0000000a,0x0000000d,0x0000000c,0x000500c7,0x0000000a,
    0x0000000f,0x0000000d,0x0000000e,0x0004006f,0x00000006,0x00000010,0x0000000f,0x000500c3,
    0x0000000a,0x00000012,0x0000000d,0x0000000e,0x0004006f,0x00000006,0x00000013,0x00000012,
    0x00050050,0x00000007,0x00000014,0x00000010,0x00000013,0x00050041,0x00000020,0x00000021,
    0x0000001f,0x0000001c,0x0004003d,0x00000015,0x00000022,0x00000021,0x0007004f,0x00000007,
    0x00000023,0x00000022,0x00000022,0x00000000,0x00000001,0x0007004f,0x00000007,0x00000027,
    0x00000022,0x00000022,0x00000002,0x00000003,0x00050085,0x00000007,0x00000028,0x00000014,
    0x00000027,0x00050081,0x00000007,0x00000029,0x00000023,0x00000028,0x00050051,0x00000006,
    0x0000002c,0x00000029,0x00000000,0x00050051,0x00000006,0x0000002d,0x00000029,0x00000001,
    0x00070050,0x00000015,0x0000002e,0x0000002c,0x0000002d,0x0000002a,0x0000002b,0x00050041,
    0x0000002f,0x00000030,0x0000001b,0x0000001c,0x0003003e,0x00000030,0x0000002e,0x00050041,
    0x00000020,0x00000033,0x0000001f,0x0000000e,0x0004003d,0x00000015,0x00000034,0x00000033,
    0x0007004f,0x00000007,0x00000035,0x00000034,0x00000034,0x00000000,0x00000001,0x0007004f,
    0x00000007,0x00000039,0x00000034,0x00000034,0x00000002,0x00000003,0x00050085,0x00000007,
    0x0000003a,0x00000014,0x00000039,0x00050081,0x00000007,0x0000003b,0x00000035,0x0000003a,
    0x0003003e,0x00000032,0x0000003b,0x000100fd,0x00010038,
};
static const uint32_t frag[] = {
    0x07230203,0x00010600,0x000d000b,0x00000037,0x00000000,0x00020011,0x00000001,0x0006000b,
    0x00000001,0x4c534c47,0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,
    0x0009000f,0x00000004,0x00000004,0x6e69616d,0x00000000,0x00000009,0x0000000d,0x0000001e,
    0x00000022,0x00030010,0x00000004,0x00000007,0x00040047,0x00000009,0x0000001e,0x00000000,
    0x00030047,0x0000000b,0x00000002,0x00050048,0x0000000b,0x00000000,0x00000023,0x00000000,
    0x00050048,0x0000000b,0x00000001,0x00000023,0x00000010,0x00050048,0x0000000b,0x00000002,
    0x00000023,0x00000020,0x00050048,0x0000000b,0x00000003,0x00000023,0x00000030,0x00040047,
    0x0000001e,0x00000021,0x00000000,0x00040047,0x0000001e,0x00000022,0x00000000,0x00040047,
    0x00000022,0x0000001e,0x00000000,0x00020013,0x00000002,0x00030021,0x00000003,0x00000002,
    0x00030016,0x00000006,0x00000020,0x00040017,0x00000007,0x00000006,0x00000004,0x00040020,
    0x00000008,0x00000003,0x00000007,0x0004003b,0x00000008,0x00000009,0x00000003,0x00040015,
    0x0000000a,0x00000020,0x00000001,0x0006001e,0x0000000b,0x00000007,0x00000007,0x00000007,
    0x0000000a,0x00040020,0x0000000c,0x00000009,0x0000000b,0x0004003b,0x0000000c,0x0000000d,
    0x00000009,0x0004002b,0x0000000a,0x0000000e,0x00000002,0x00040020,0x0000000f,0x00000009,
    0x00000007,0x0004002b,0x0000000a,0x00000012,0x00000003,0x00040020,0x00000013,0x00000009,
    0x0000000a,0x0004002b,0x0000000a,0x00000016,0x00000001,0x00020014,0x00000017,0x00090019,
    0x0000001b,0x00000006,0x00000001,0x00000000,0x00000000,0x00000000,0x00000001,0x00000000,
    0x0003001b,0x0000001c,0x0000001b,0x00040020,0x0000001d,0x00000000,0x0000001c,0x0004003b,
    0x0000001d,0x0000001e,0x00000000,0x00040017,0x00000020,0x00000006,0x00000002,0x00040020,
    0x00000021,0x00000001,0x00000020,0x0004003b,0x00000021,0x00000022,0x00000001,0x00040015,
    0x0000002f,0x00000020,0x00000000,0x0004002b,0x0000002f,0x00000032,0x00000003,0x00040020,
    0x00000033,0x00000003,0x00000006,0x00050036,0x00000002,0x00000004,0x00000000,0x00000003,
    0x000200f8,0x00000005,0x00050041,0x0000000f,0x00000010,0x0000000d,0x0000000e,0x0004003d,
    0x00000007,0x00000011,0x00000010,0x0003003e,0x00000009,0x00000011,0x00050041,0x00000013,
    0x00000014,0x0000000d,0x00000012,0x0004003d,0x0000000a,0x00000015,0x00000014,0x000500aa,
    0x00000017,0x00000018,0x00000015,0x00000016,0x000300f7,0x0000001a,0x00000000,0x000400fa,
    0x00000018,0x00000019,0x0000001a,0x000200f8,0x00000019,0x0004003d,0x0000001c,0x0000001f,
    0x0000001e,0x0004003d,0x00000020,0x00000023,0x00000022,0x00050057,0x00000007,0x00000024,
    0x0000001f,0x00000023,0x0004003d,0x00000007,0x00000025,0x00000009,0x00050085,0x00000007,
    0x00000026,0x00000025,0x00000024,0x0003003e,0x00000009,0x00000026,0x000200f9,0x0000001a,
    0x000200f8,0x0000001a,0x000500aa,0x00000017,0x00000029,0x00000015,0x0000000e,0x000300f7,
    0x0000002b,0x00000000,0x000400fa,0x00000029,0x0000002a,0x0000002b,0x000200f8,0x0000002a,
    0x0004003d,0x0000001c,0x0000002c,0x0000001e,0x0004003d,0x00000020,0x0000002d,0x00000022,
    0x00050057,0x00000007,0x0000002e,0x0000002c,0x0000002d,0x00050051,0x00000006,0x00000031,
    0x0000002e,0x00000000,0x00050041,0x00000033,0x00000034,0x00000009,0x00000032,0x0004003d,
    0x00000006,0x00000035,0x00000034,0x00050085,0x00000006,0x00000036,0x00000035,0x00000031,
    0x0003003e,0x00000034,0x00000036,0x000200f9,0x0000002b,0x000200f8,0x0000002b,0x000100fd,
    0x00010038,
};

#define ST(x) .sType = VK_STRUCTURE_TYPE_##x
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define DMA VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT
#define SYNC VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT
#define RGBA VK_FORMAT_R8G8B8A8_UNORM
#define STAGES (VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT)
#define ALL VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT
#define IGNORED VK_QUEUE_FAMILY_IGNORED
#define TILING VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT
#define FN(name) ((PFN_##name)vkGetDeviceProcAddr(r->dev, #name))
#define TRY(expr) do { int rc_ = (expr); if (rc_) return rc_; } while (0)
#define VK(expr) TRY(status(r, (expr)))
enum { OK, LOST, OOM, MODIFIER, INVALID, SUBMIT, READBACK };
static const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
static const VkImageSubresourceLayers layer = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};

typedef struct {
    VkImage image;
    VkImageView view;
    VkDeviceMemory memory;
    VkDescriptorSet set;
} Image;

typedef struct Buffer {
    struct Buffer *next;
    uint64_t id, bytes, modifier;
    uint32_t width, height, fourcc, stride, offset, usage;
    int fd;
    void *pixels;
    bool used;
    Image gpu;
} Buffer;

typedef struct Output {
    struct Output *next;
    uint64_t id;
    uint32_t width, height;
    Image gpu;
    bool ready, scanout;
    uint64_t modifier;
} Output;

typedef struct {
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;
    VkSemaphore release;
    bool pending;
} Batch;

typedef struct {
    VkBuffer buffer;
    VkDeviceMemory memory;
    void *map;
} Staging;

typedef struct {
    float bounds[4], uv[4], tint[4];
    int32_t mode;
} Push;

typedef struct Capture Capture;

// The NVIDIA driver leaks per-thread state whenever a thread that destroyed
// Vulkan objects exits, so one worker lives as long as the Renderer.
typedef struct {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t ready, idle;
    Capture *jobs[16];
    unsigned head, count; // count includes the job being finished
    bool stop;
} CaptureQueue;

typedef struct {
    VkInstance instance;
    VkPhysicalDevice gpu;
    VkPhysicalDeviceProperties props;
    uint32_t family;
    bool cpu, lost, dma, sync;
    int render_fd;
    uint64_t generation;
    Buffer *buffers;
    VkDevice dev;
    VkQueue queue;
    VkDescriptorPool descriptors;
    VkDescriptorSetLayout sets;
    VkPipelineLayout layout;
    VkPipeline pipeline, bgra;
    VkShaderModule vs, fs;
    VkSampler nearest, linear;
    Image atlas;
    Output *outputs;
    Batch frames[3];
    unsigned frame;
    CaptureQueue *captures;
} Renderer;

static int status(Renderer *r, VkResult result) {
    if (!result) return OK;
    if (result == VK_ERROR_DEVICE_LOST) { r->lost = true; return LOST; }
    if (result == VK_ERROR_OUT_OF_HOST_MEMORY || result == VK_ERROR_OUT_OF_DEVICE_MEMORY ||
        result == VK_ERROR_OUT_OF_POOL_MEMORY) return OOM;
    if (result == VK_ERROR_FORMAT_NOT_SUPPORTED) return MODIFIER;
    if (result == VK_ERROR_INVALID_EXTERNAL_HANDLE) return INVALID;
    return SUBMIT;
}

static int select_gpu(Renderer *r, bool software, uint32_t maj, uint32_t min) {
    VkApplicationInfo app = {ST(APPLICATION_INFO), .pApplicationName="bleed", .apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo ci = {ST(INSTANCE_CREATE_INFO), .pApplicationInfo=&app};
    VK(vkCreateInstance(&ci,NULL,&r->instance));
    VkPhysicalDevice list[64];
    uint32_t n=COUNT(list);
    VK(vkEnumeratePhysicalDevices(r->instance,&n,list));
    int best=0;
    for (uint32_t i=0;i<n;i++) {
        VkPhysicalDeviceDrmPropertiesEXT drm={ST(PHYSICAL_DEVICE_DRM_PROPERTIES_EXT)};
        VkPhysicalDevicePCIBusInfoPropertiesEXT pci={ST(PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT),.pNext=&drm};
        VkPhysicalDeviceProperties2 p={ST(PHYSICAL_DEVICE_PROPERTIES_2),.pNext=&pci};
        vkGetPhysicalDeviceProperties2(list[i],&p);
        bool cpu=p.properties.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU;
        if (p.properties.apiVersion<VK_API_VERSION_1_3 || (software && !cpu)) continue;
        if (maj && (!drm.hasRender || drm.renderMajor!=maj || drm.renderMinor!=min)) continue;
        int score=1;
        char path[128];
        if (!cpu) {
            snprintf(path,sizeof(path),"/dev/dri/by-path/pci-%04x:%02x:%02x.%u-render",
                     pci.pciDomain,pci.pciBus,pci.pciDevice,pci.pciFunction);
            struct stat s;
            if (!drm.hasRender || stat(path,&s) || major(s.st_rdev)!=drm.renderMajor || minor(s.st_rdev)!=drm.renderMinor) continue;
            score=p.properties.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 4 : 2;
            if (!pci.pciDomain && pci.pciBus==1 && !pci.pciDevice && !pci.pciFunction) score++;
        }
        if (score<=best) continue;
        VkQueueFamilyProperties queues[64];
        uint32_t count=COUNT(queues);
        vkGetPhysicalDeviceQueueFamilyProperties(list[i],&count,queues);
        for (uint32_t j=0;j<count;j++) if (queues[j].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            int fd=cpu ? -1 : open(path,O_RDWR|O_CLOEXEC);
            if (!cpu && fd<0) break;
            if (r->render_fd>=0) close(r->render_fd);
            r->render_fd=fd;
            r->gpu=list[i]; r->props=p.properties; r->family=j; r->cpu=cpu; best=score;
            break;
        }
    }
    return best ? OK : SUBMIT;
}

static int create_device(Renderer *r) {
    static const char *names[]={"VK_KHR_dynamic_rendering","VK_KHR_synchronization2","VK_KHR_timeline_semaphore",
        "VK_KHR_external_memory_fd","VK_EXT_external_memory_dma_buf","VK_EXT_image_drm_format_modifier",
        "VK_EXT_queue_family_foreign","VK_KHR_external_semaphore_fd","VK_KHR_global_priority"};
    VkExtensionProperties props[1024];
    uint32_t n=COUNT(props), count=0;
    VK(vkEnumerateDeviceExtensionProperties(r->gpu,NULL,&n,props));
    const char *enabled[COUNT(names)];
    bool has[COUNT(names)]={0};
    for (unsigned i=0;i<COUNT(names);i++) for (unsigned j=0;j<n;j++) {
        if (!strcmp(props[j].extensionName,names[i])) {
            has[i]=true; enabled[count++]=names[i]; break;
        }
    }
    r->dma=has[3] && has[4] && has[5] && has[6];
    VkPhysicalDeviceExternalSemaphoreInfo si={ST(PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO),.handleType=SYNC};
    VkExternalSemaphoreProperties sp={ST(EXTERNAL_SEMAPHORE_PROPERTIES)};
    vkGetPhysicalDeviceExternalSemaphoreProperties(r->gpu,&si,&sp);
    r->sync=has[7] && (sp.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT);
    if (!r->cpu && !r->sync) return SUBMIT;
    float priority=1;
    VkDeviceQueueGlobalPriorityCreateInfoKHR high={ST(DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR),.globalPriority=VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR};
    VkDeviceQueueCreateInfo q={ST(DEVICE_QUEUE_CREATE_INFO),.queueFamilyIndex=r->family,.queueCount=1,
        .pQueuePriorities=&priority,.pNext=has[8] && !r->cpu ? &high : NULL};
    VkPhysicalDeviceVulkan12Features f12={ST(PHYSICAL_DEVICE_VULKAN_1_2_FEATURES),.timelineSemaphore=1};
    VkPhysicalDeviceVulkan13Features f13={ST(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES),.pNext=&f12,.dynamicRendering=1,.synchronization2=1};
    VkDeviceCreateInfo ci={ST(DEVICE_CREATE_INFO),.pNext=&f13,.queueCreateInfoCount=1,.pQueueCreateInfos=&q,
        .enabledExtensionCount=count,.ppEnabledExtensionNames=enabled};
    VkDevice dev;
    VkResult result=vkCreateDevice(r->gpu,&ci,NULL,&dev);
    if (q.pNext && result==VK_ERROR_NOT_PERMITTED_KHR) {
        q.pNext=NULL;
        result=vkCreateDevice(r->gpu,&ci,NULL,&dev);
    }
    VK(result);
    r->dev=dev;
    vkGetDeviceQueue(dev,r->family,0,&r->queue);
    return OK;
}

static int wait_batch(Renderer *r, Batch *b) {
    if (b->pending) {
        VK(vkWaitForFences(r->dev,1,&b->fence,VK_TRUE,UINT64_MAX));
        b->pending=false;
    }
    return OK;
}

static void drop_batch(VkDevice dev, Batch *b) {
    vkDestroySemaphore(dev,b->release,NULL);
    vkDestroyFence(dev,b->fence,NULL);
    vkDestroyCommandPool(dev,b->pool,NULL);
    *b=(Batch){0};
}

static int begin(Renderer *r, Batch *b) {
    if (b->cmd) {
        TRY(wait_batch(r,b));
        VK(vkResetCommandPool(r->dev,b->pool,0));
        VK(vkResetFences(r->dev,1,&b->fence));
    } else {
        VkCommandPoolCreateInfo pc={ST(COMMAND_POOL_CREATE_INFO),.queueFamilyIndex=r->family};
        VK(vkCreateCommandPool(r->dev,&pc,NULL,&b->pool));
        VkFenceCreateInfo fc={ST(FENCE_CREATE_INFO)};
        VK(vkCreateFence(r->dev,&fc,NULL,&b->fence));
        VkCommandBufferAllocateInfo ac={ST(COMMAND_BUFFER_ALLOCATE_INFO),.commandPool=b->pool,.commandBufferCount=1};
        VK(vkAllocateCommandBuffers(r->dev,&ac,&b->cmd));
    }
    VkCommandBufferBeginInfo info={ST(COMMAND_BUFFER_BEGIN_INFO),.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkBeginCommandBuffer(b->cmd,&info));
    return OK;
}

static int submit(Renderer *r, Batch *b, int *fd) {
    VK(vkEndCommandBuffer(b->cmd));
    if (fd && r->sync && !b->release) {
        VkExportSemaphoreCreateInfo exp={ST(EXPORT_SEMAPHORE_CREATE_INFO),.handleTypes=SYNC};
        VkSemaphoreCreateInfo sc={ST(SEMAPHORE_CREATE_INFO),.pNext=&exp};
        VK(vkCreateSemaphore(r->dev,&sc,NULL,&b->release));
    }
    VkCommandBufferSubmitInfo cs={ST(COMMAND_BUFFER_SUBMIT_INFO),.commandBuffer=b->cmd};
    VkSemaphoreSubmitInfo signal={ST(SEMAPHORE_SUBMIT_INFO),.semaphore=b->release,.stageMask=ALL};
    VkSubmitInfo2 info={ST(SUBMIT_INFO_2),.commandBufferInfoCount=1,.pCommandBufferInfos=&cs,
        .signalSemaphoreInfoCount=b->release ? 1 : 0,.pSignalSemaphoreInfos=&signal};
    VK(vkQueueSubmit2(r->queue,1,&info,b->fence));
    b->pending=true;
    if (!fd) return OK;
    *fd=-1;
    if (!b->release) return wait_batch(r,b);
    VkSemaphoreGetFdInfoKHR get={ST(SEMAPHORE_GET_FD_INFO_KHR),.semaphore=b->release,.handleType=SYNC};
    VkResult result=FN(vkGetSemaphoreFdKHR)(r->dev,&get,fd);
    if (result) {
        TRY(wait_batch(r,b));
        vkDestroySemaphore(r->dev,b->release,NULL);
        b->release=VK_NULL_HANDLE;
    }
    return status(r,result);
}

static void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout old, VkImageLayout next,
                       uint32_t from, uint32_t to) {
    VkImageMemoryBarrier2 bar={ST(IMAGE_MEMORY_BARRIER_2),.srcQueueFamilyIndex=from,.dstQueueFamilyIndex=to,
        .image=image,.subresourceRange=range,.oldLayout=old,.newLayout=next,
        .srcStageMask=ALL,.dstStageMask=ALL,.srcAccessMask=VK_ACCESS_2_MEMORY_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_2_MEMORY_READ_BIT|VK_ACCESS_2_MEMORY_WRITE_BIT};
    VkDependencyInfo dep={ST(DEPENDENCY_INFO),.imageMemoryBarrierCount=1,.pImageMemoryBarriers=&bar};
    vkCmdPipelineBarrier2(cmd,&dep);
}

static int memory_type(Renderer *r, uint32_t bits, VkMemoryPropertyFlags flags, uint32_t *index) {
    VkPhysicalDeviceMemoryProperties p;
    vkGetPhysicalDeviceMemoryProperties(r->gpu,&p);
    for (unsigned i=0;i<p.memoryTypeCount;i++) {
        if ((bits&(1u<<i)) && (p.memoryTypes[i].propertyFlags&flags)==flags) {
            *index=i;
            return OK;
        }
    }
    return OOM;
}

static int staging(Renderer *r, Staging *s, size_t size, bool readback) {
    VkBufferCreateInfo ci={ST(BUFFER_CREATE_INFO),.size=size,
        .usage=readback ? VK_BUFFER_USAGE_TRANSFER_DST_BIT : VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VK(vkCreateBuffer(r->dev,&ci,NULL,&s->buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(r->dev,s->buffer,&req);
    VkMemoryAllocateInfo ai={ST(MEMORY_ALLOCATE_INFO),.allocationSize=req.size};
    TRY(memory_type(r,req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        (readback ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),&ai.memoryTypeIndex));
    VK(vkAllocateMemory(r->dev,&ai,NULL,&s->memory));
    VK(vkBindBufferMemory(r->dev,s->buffer,s->memory,0));
    VK(vkMapMemory(r->dev,s->memory,0,VK_WHOLE_SIZE,0,&s->map));
    return OK;
}

static void drop_staging(VkDevice dev, Staging *s) {
    if (s->map) vkUnmapMemory(dev,s->memory);
    vkDestroyBuffer(dev,s->buffer,NULL);
    vkFreeMemory(dev,s->memory,NULL);
}

static void drop_image(Renderer *r, Image *im) {
    if (!r->dev) return;
    if (im->set) vkFreeDescriptorSets(r->dev,r->descriptors,1,&im->set);
    vkDestroyImageView(r->dev,im->view,NULL);
    vkDestroyImage(r->dev,im->image,NULL);
    vkFreeMemory(r->dev,im->memory,NULL);
    *im=(Image){0};
}

static int check_modifier(Renderer *r, Buffer *b, VkImageCreateInfo *ci) {
    if (!r->dma || b->modifier==DRM_FORMAT_MOD_INVALID) return MODIFIER;
    VkFormatFeatureFlags need=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if (b->usage) {
        need|=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
        ci->usage|=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    VkDrmFormatModifierPropertiesListEXT list={ST(DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT)};
    VkFormatProperties2 p={ST(FORMAT_PROPERTIES_2),.pNext=&list};
    vkGetPhysicalDeviceFormatProperties2(r->gpu,ci->format,&p);
    if (!list.drmFormatModifierCount) return MODIFIER;
    list.pDrmFormatModifierProperties=calloc(list.drmFormatModifierCount,sizeof(VkDrmFormatModifierPropertiesEXT));
    if (!list.pDrmFormatModifierProperties) return OOM;
    vkGetPhysicalDeviceFormatProperties2(r->gpu,ci->format,&p);
    bool found=false;
    for (unsigned i=0;i<list.drmFormatModifierCount;i++) {
        VkDrmFormatModifierPropertiesEXT m=list.pDrmFormatModifierProperties[i];
        if (m.drmFormatModifier==b->modifier && m.drmFormatModifierPlaneCount==1 &&
            (m.drmFormatModifierTilingFeatures&need)==need) found=true;
    }
    free(list.pDrmFormatModifierProperties);
    if (!found) return MODIFIER;
    VkPhysicalDeviceImageDrmFormatModifierInfoEXT mi={ST(PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT),
        .drmFormatModifier=b->modifier,.sharingMode=VK_SHARING_MODE_EXCLUSIVE};
    VkPhysicalDeviceExternalImageFormatInfo ei={ST(PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO),.pNext=&mi,.handleType=DMA};
    VkPhysicalDeviceImageFormatInfo2 ii={ST(PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2),.pNext=&ei,.format=ci->format,
        .type=ci->imageType,.tiling=TILING,.usage=ci->usage};
    VkExternalImageFormatProperties ex={ST(EXTERNAL_IMAGE_FORMAT_PROPERTIES)};
    VkImageFormatProperties2 out={ST(IMAGE_FORMAT_PROPERTIES_2),.pNext=&ex};
    VK(vkGetPhysicalDeviceImageFormatProperties2(r->gpu,&ii,&out));
    if (!(ex.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)) return MODIFIER;
    if (b->width>out.imageFormatProperties.maxExtent.width || b->height>out.imageFormatProperties.maxExtent.height) return INVALID;
    return OK;
}

static int image(Renderer *r, Image *im, uint32_t w, uint32_t h, VkFormat fmt, VkSampler sampler, Buffer *dma) {
    VkImageCreateInfo ci={ST(IMAGE_CREATE_INFO),.imageType=VK_IMAGE_TYPE_2D,.format=fmt,.extent={w,h,1},
        .mipLevels=1,.arrayLayers=1,.samples=1,.tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=sampler ? VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT :
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VkSubresourceLayout plane={0};
    VkImageDrmFormatModifierExplicitCreateInfoEXT mod={ST(IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT),
        .drmFormatModifierPlaneCount=1,.pPlaneLayouts=&plane};
    VkExternalMemoryImageCreateInfo ext={ST(EXTERNAL_MEMORY_IMAGE_CREATE_INFO),.pNext=&mod,.handleTypes=DMA};
    VkMemoryFdPropertiesKHR props={ST(MEMORY_FD_PROPERTIES_KHR),.memoryTypeBits=UINT32_MAX};
    if (dma) {
        plane.offset=dma->offset;
        plane.rowPitch=dma->stride;
        mod.drmFormatModifier=dma->modifier;
        ci.pNext=&ext;
        ci.tiling=TILING;
        ci.usage=VK_IMAGE_USAGE_SAMPLED_BIT;
        TRY(check_modifier(r,dma,&ci));
        VK(FN(vkGetMemoryFdPropertiesKHR)(r->dev,DMA,dma->fd,&props));
    }
    VK(vkCreateImage(r->dev,&ci,NULL,&im->image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(r->dev,im->image,&req);
    VkMemoryDedicatedAllocateInfo dedicated={ST(MEMORY_DEDICATED_ALLOCATE_INFO),.image=im->image};
    VkImportMemoryFdInfoKHR imp={ST(IMPORT_MEMORY_FD_INFO_KHR),.pNext=&dedicated,.handleType=DMA};
    VkMemoryAllocateInfo ai={ST(MEMORY_ALLOCATE_INFO),.allocationSize=req.size};
    TRY(memory_type(r,req.memoryTypeBits&props.memoryTypeBits,dma ? 0 : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,&ai.memoryTypeIndex));
    if (dma) {
        if (dma->bytes<req.size) return INVALID;
        imp.fd=fcntl(dma->fd,F_DUPFD_CLOEXEC,0);
        if (imp.fd<0) return OOM;
        ai.pNext=&imp;
    }
    VkResult result=vkAllocateMemory(r->dev,&ai,NULL,&im->memory);
    if (result && dma) close(imp.fd); // Vulkan consumes it only on success.
    VK(result);
    VK(vkBindImageMemory(r->dev,im->image,im->memory,0));
    VkImageViewCreateInfo vi={ST(IMAGE_VIEW_CREATE_INFO),.image=im->image,.viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=fmt,.subresourceRange=range};
    if (dma && (dma->fourcc==DRM_FORMAT_XRGB8888 || dma->fourcc==DRM_FORMAT_XBGR8888)) vi.components.a=VK_COMPONENT_SWIZZLE_ONE;
    VK(vkCreateImageView(r->dev,&vi,NULL,&im->view));
    if (sampler) {
        VkDescriptorSetAllocateInfo alloc={ST(DESCRIPTOR_SET_ALLOCATE_INFO),.descriptorPool=r->descriptors,
            .descriptorSetCount=1,.pSetLayouts=&r->sets};
        VK(vkAllocateDescriptorSets(r->dev,&alloc,&im->set));
        VkDescriptorImageInfo di={sampler,im->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write={ST(WRITE_DESCRIPTOR_SET),.dstSet=im->set,.descriptorCount=1,
            .descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,.pImageInfo=&di};
        vkUpdateDescriptorSets(r->dev,1,&write,0,NULL);
    }
    return OK;
}

static int upload(Renderer *r, Image *im, uint32_t w, uint32_t h, const void *pixels, size_t len) {
    Staging s={0};
    Batch b={0};
    int rc=staging(r,&s,len,false);
    if (!rc) rc=begin(r,&b);
    if (!rc) {
        memcpy(s.map,pixels,len);
        transition(b.cmd,im->image,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,IGNORED,IGNORED);
        VkBufferImageCopy copy={.imageSubresource=layer,.imageExtent={w,h,1}};
        vkCmdCopyBufferToImage(b.cmd,s.buffer,im->image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
        transition(b.cmd,im->image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,IGNORED,IGNORED);
        rc=submit(r,&b,NULL);
        if (!rc) rc=wait_batch(r,&b);
    }
    drop_batch(r->dev,&b);
    drop_staging(r->dev,&s);
    return rc;
}

static int rebuild(Renderer *r, Buffer *b) {
    if (b->fd<0) {
        TRY(image(r,&b->gpu,b->width,b->height,RGBA,r->linear,NULL));
        return upload(r,&b->gpu,b->width,b->height,b->pixels,b->bytes);
    }
    VkFormat fmt;
    switch (b->fourcc) {
        case DRM_FORMAT_XRGB8888: case DRM_FORMAT_ARGB8888: fmt=VK_FORMAT_B8G8R8A8_UNORM; break;
        case DRM_FORMAT_XBGR8888: case DRM_FORMAT_ABGR8888: fmt=RGBA; break;
        case DRM_FORMAT_ABGR2101010: fmt=VK_FORMAT_A2B10G10R10_UNORM_PACK32; break;
        default: return MODIFIER;
    }
    return image(r,&b->gpu,b->width,b->height,fmt,r->linear,b);
}

// Five ink columns in an 8x8 cell. Rows, top to bottom, printable ASCII 32..126.
static int create_atlas(Renderer *r) {
    static const uint8_t rows[][7]={
        {0},{4,4,4,4,4,0,4},{10,10,10},{10,31,10,10,31,10},{4,15,20,14,5,30,4},
        {24,25,2,4,8,19,3},{12,18,20,8,21,18,13},{4,4,8},{2,4,8,8,8,4,2},{8,4,2,2,2,4,8},
        {0,4,21,14,21,4},{0,4,4,31,4,4},{0,0,0,0,0,4,8},{0,0,0,31},{0,0,0,0,0,0,4},{1,1,2,4,8,16,16},
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
        {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
        {14,17,17,14,17,17,14},{14,17,17,15,1,1,14},{0,0,4,0,0,4},{0,0,4,0,0,4,8},
        {2,4,8,16,8,4,2},{0,0,31,0,31},{8,4,2,1,2,4,8},{14,17,1,2,4,0,4},{14,17,23,21,23,16,14},
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},{30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{15,16,16,23,17,17,15},{17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},{14,8,8,8,8,8,14},{16,16,8,4,2,1,1},{14,2,2,2,2,2,14},
        {4,10,17},{0,0,0,0,0,0,31},{8,4,2},
        {0,0,14,1,15,17,15},{16,16,30,17,17,17,30},{0,0,15,16,16,16,15},{1,1,15,17,17,17,15},
        {0,0,14,17,31,16,14},{6,8,8,30,8,8,8},{0,15,17,17,15,1,14},{16,16,30,17,17,17,17},
        {4,0,12,4,4,4,14},{2,0,6,2,2,18,12},{16,16,18,20,24,20,18},{12,4,4,4,4,4,14},
        {0,0,26,21,21,21,21},{0,0,30,17,17,17,17},{0,0,14,17,17,17,14},{0,30,17,17,30,16,16},
        {0,15,17,17,15,1,1},{0,0,22,25,16,16,16},{0,0,15,16,14,1,30},{8,8,30,8,8,8,6},
        {0,0,17,17,17,17,15},{0,0,17,17,17,10,4},{0,0,17,17,21,21,10},{0,0,17,10,4,10,17},
        {0,17,17,17,15,1,14},{0,0,31,2,4,8,31},{2,4,4,8,4,4,2},{4,4,4,4,4,4,4},{8,4,4,2,4,4,8},{0,0,9,22}
    };
    _Static_assert(COUNT(rows)==95,"printable ASCII");
    uint8_t atlas[64][128]={0};
    for (unsigned g=32;g<=126;g++) for (unsigned y=0;y<7;y++) for (unsigned x=0;x<5;x++) {
        if (rows[g-32][y]&(16>>x)) atlas[8*(g/16)+y][8*(g%16)+1+x]=255;
    }
    TRY(image(r,&r->atlas,128,64,VK_FORMAT_R8_UNORM,r->nearest,NULL));
    return upload(r,&r->atlas,128,64,atlas,sizeof(atlas));
}

static int create_pipeline(Renderer *r) {
    VkDescriptorSetLayoutBinding binding={.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo sets={ST(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),.bindingCount=1,.pBindings=&binding};
    VK(vkCreateDescriptorSetLayout(r->dev,&sets,NULL,&r->sets));
    VkDescriptorPoolSize size={VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1025};
    VkDescriptorPoolCreateInfo pool={ST(DESCRIPTOR_POOL_CREATE_INFO),.flags=VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
        .maxSets=size.descriptorCount,.poolSizeCount=1,.pPoolSizes=&size};
    VK(vkCreateDescriptorPool(r->dev,&pool,NULL,&r->descriptors));
    VkPushConstantRange push={STAGES,0,sizeof(Push)};
    VkPipelineLayoutCreateInfo layout={ST(PIPELINE_LAYOUT_CREATE_INFO),.setLayoutCount=1,.pSetLayouts=&r->sets,
        .pushConstantRangeCount=1,.pPushConstantRanges=&push};
    VK(vkCreatePipelineLayout(r->dev,&layout,NULL,&r->layout));
    VkSamplerCreateInfo sampler={ST(SAMPLER_CREATE_INFO),.addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VK(vkCreateSampler(r->dev,&sampler,NULL,&r->nearest));
    sampler.magFilter=sampler.minFilter=VK_FILTER_LINEAR;
    VK(vkCreateSampler(r->dev,&sampler,NULL,&r->linear));
    VkShaderModuleCreateInfo shader={ST(SHADER_MODULE_CREATE_INFO),.codeSize=sizeof(vert),.pCode=vert};
    VK(vkCreateShaderModule(r->dev,&shader,NULL,&r->vs));
    shader.pCode=frag; shader.codeSize=sizeof(frag);
    VK(vkCreateShaderModule(r->dev,&shader,NULL,&r->fs));
    VkPipelineShaderStageCreateInfo stages[]={
        {ST(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_VERTEX_BIT,.module=r->vs,.pName="main"},
        {ST(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_FRAGMENT_BIT,.module=r->fs,.pName="main"}};
    VkPipelineVertexInputStateCreateInfo vi={ST(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO)};
    VkPipelineInputAssemblyStateCreateInfo ia={ST(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO),.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP};
    VkPipelineViewportStateCreateInfo vp={ST(PIPELINE_VIEWPORT_STATE_CREATE_INFO),.viewportCount=1,.scissorCount=1};
    VkPipelineRasterizationStateCreateInfo rs={ST(PIPELINE_RASTERIZATION_STATE_CREATE_INFO),.lineWidth=1};
    VkPipelineMultisampleStateCreateInfo ms={ST(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO),.rasterizationSamples=1};
    VkPipelineColorBlendAttachmentState blend={.blendEnable=1,.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,.colorWriteMask=15};
    VkPipelineColorBlendStateCreateInfo bs={ST(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO),.attachmentCount=1,.pAttachments=&blend};
    VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn={ST(PIPELINE_DYNAMIC_STATE_CREATE_INFO),.dynamicStateCount=2,.pDynamicStates=states};
    VkFormat format=RGBA;
    VkPipelineRenderingCreateInfo render={ST(PIPELINE_RENDERING_CREATE_INFO),.colorAttachmentCount=1,.pColorAttachmentFormats=&format};
    VkGraphicsPipelineCreateInfo ci={ST(GRAPHICS_PIPELINE_CREATE_INFO),.pNext=&render,.stageCount=2,.pStages=stages,
        .pVertexInputState=&vi,.pInputAssemblyState=&ia,.pViewportState=&vp,.pRasterizationState=&rs,.pMultisampleState=&ms,
        .pColorBlendState=&bs,.pDynamicState=&dyn,.layout=r->layout};
    VK(vkCreateGraphicsPipelines(r->dev,VK_NULL_HANDLE,1,&ci,NULL,&r->pipeline));
    if (r->dma) {
        format=VK_FORMAT_B8G8R8A8_UNORM;
        VK(vkCreateGraphicsPipelines(r->dev,VK_NULL_HANDLE,1,&ci,NULL,&r->bgra));
    }
    return create_atlas(r);
}

static void finish_capture(Capture *c);

static void *capture_worker(void *arg) {
    CaptureQueue *q=arg;
    pthread_mutex_lock(&q->lock);
    for (;;) {
        while (!q->count && !q->stop) pthread_cond_wait(&q->ready,&q->lock);
        if (!q->count) break;
        Capture *c=q->jobs[q->head];
        pthread_mutex_unlock(&q->lock);
        finish_capture(c);
        pthread_mutex_lock(&q->lock);
        q->head=(q->head+1)%COUNT(q->jobs);
        if (!--q->count) pthread_cond_signal(&q->idle);
    }
    pthread_mutex_unlock(&q->lock);
    return NULL;
}

static int open_captures(Renderer *r) {
    CaptureQueue *q=calloc(1,sizeof(*q));
    if (!q) return OOM;
    pthread_mutex_init(&q->lock,NULL);
    pthread_cond_init(&q->ready,NULL);
    pthread_cond_init(&q->idle,NULL);
    // Process signals belong to the compositor's signalfd, never to this thread.
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK,&all,&old);
    int rc=pthread_create(&q->thread,NULL,capture_worker,q);
    pthread_sigmask(SIG_SETMASK,&old,NULL);
    if (rc) { free(q); return OOM; }
    r->captures=q;
    return OK;
}

static bool captures_full(CaptureQueue *q) {
    pthread_mutex_lock(&q->lock);
    bool full=q->count==COUNT(q->jobs);
    pthread_mutex_unlock(&q->lock);
    return full;
}

// Only the owner thread pushes, so a slot seen free stays free until here.
static void push_capture(CaptureQueue *q, Capture *c) {
    pthread_mutex_lock(&q->lock);
    q->jobs[(q->head+q->count++)%COUNT(q->jobs)]=c;
    pthread_cond_signal(&q->ready);
    pthread_mutex_unlock(&q->lock);
}

static void drain_captures(CaptureQueue *q) {
    pthread_mutex_lock(&q->lock);
    while (q->count) pthread_cond_wait(&q->idle,&q->lock);
    pthread_mutex_unlock(&q->lock);
}

static void close_captures(CaptureQueue *q) {
    pthread_mutex_lock(&q->lock);
    q->stop=true;
    pthread_cond_signal(&q->ready);
    pthread_mutex_unlock(&q->lock);
    pthread_join(q->thread,NULL);
    pthread_cond_destroy(&q->idle);
    pthread_cond_destroy(&q->ready);
    pthread_mutex_destroy(&q->lock);
    free(q);
}

static void shutdown_device(Renderer *r) {
    if (r->captures) drain_captures(r->captures);
    if (!r->dev) return;
    vkDeviceWaitIdle(r->dev);
    for (unsigned i=0;i<COUNT(r->frames);i++) drop_batch(r->dev,&r->frames[i]);
    while (r->outputs) {
        Output *out=r->outputs;
        r->outputs=out->next;
        drop_image(r,&out->gpu);
        free(out);
    }
    for (Buffer *b=r->buffers;b;b=b->next) drop_image(r,&b->gpu);
    drop_image(r,&r->atlas);
    vkDestroyPipeline(r->dev,r->pipeline,NULL);
    vkDestroyPipeline(r->dev,r->bgra,NULL);
    vkDestroyShaderModule(r->dev,r->vs,NULL);
    vkDestroyShaderModule(r->dev,r->fs,NULL);
    vkDestroySampler(r->dev,r->nearest,NULL);
    vkDestroySampler(r->dev,r->linear,NULL);
    vkDestroyPipelineLayout(r->dev,r->layout,NULL);
    vkDestroyDescriptorPool(r->dev,r->descriptors,NULL);
    vkDestroyDescriptorSetLayout(r->dev,r->sets,NULL);
    vkDestroyDevice(r->dev,NULL);
    *r=(Renderer){.instance=r->instance,.gpu=r->gpu,.props=r->props,.family=r->family,.cpu=r->cpu,
                  .render_fd=r->render_fd,.generation=r->generation,.buffers=r->buffers,.captures=r->captures,.lost=true};
}

int bleed_vk_reset_device(Renderer *r) {
    shutdown_device(r);
    r->lost=true;
    int rc=create_device(r);
    if (!rc) rc=create_pipeline(r);
    for (Buffer *b=r->buffers;!rc && b;b=b->next) rc=rebuild(r,b);
    if (rc) { shutdown_device(r); return rc; }
    r->generation++;
    r->lost=false;
    return OK;
}

void bleed_vk_inject_device_lost(Renderer *r) { r->lost=true; }

static void release_buffer(Renderer *r, Buffer *b) {
    drop_image(r,&b->gpu);
    free(b->pixels);
    if (b->fd>=0) close(b->fd);
    free(b);
}

void bleed_vk_close(Renderer *r) {
    shutdown_device(r);
    if (r->captures) close_captures(r->captures);
    while (r->buffers) {
        Buffer *b=r->buffers;
        r->buffers=b->next;
        release_buffer(r,b);
    }
    if (r->render_fd>=0) close(r->render_fd);
    vkDestroyInstance(r->instance,NULL);
    free(r);
}

Renderer *bleed_vk_open(bool software, uint32_t maj, uint32_t min, int *rc) {
    Renderer *r=calloc(1,sizeof(*r));
    if (!r) { *rc=OOM; return NULL; }
    r->render_fd=-1;
    *rc=open_captures(r);
    if (!*rc) *rc=select_gpu(r,software,maj,min);
    if (!*rc) *rc=bleed_vk_reset_device(r);
    if (*rc) { bleed_vk_close(r); return NULL; }
    return r;
}

size_t bleed_vk_device_name(Renderer *r, uint8_t *out, size_t capacity) {
    size_t len=strlen(r->props.deviceName);
    if (len>capacity) return 0;
    memcpy(out,r->props.deviceName,len);
    return len;
}

// Like Renderer.Sim, count retained client resources, not internal targets,
// command buffers, binary semaphores or caller-owned completion fds. DRM
// syncobjs are owned by the display/poller, never created by this leaf.
void bleed_vk_counters(Renderer *r, uint64_t *images, uint64_t *bytes, uint64_t *fds, uint64_t *gen) {
    *images=*bytes=*fds=0;
    for (Buffer *b=r->buffers;b;b=b->next) {
        *images+=b->gpu.image!=VK_NULL_HANDLE;
        *bytes+=b->gpu.memory ? b->bytes : 0;
        *fds+=b->fd>=0;
    }
    *gen=r->generation;
}

static Buffer **lookup(Renderer *r, uint64_t id) {
    Buffer **p=&r->buffers;
    while (*p && (*p)->id!=id) p=&(*p)->next;
    return p;
}

static bool extent(Renderer *r, uint32_t w, uint32_t h) {
    uint32_t max=r->props.limits.maxImageDimension2D;
    return w && h && w<=max && h<=max && w<=UINT32_MAX/4;
}

static int retain(Renderer *r, Buffer desc, const void *pixels) {
    if (r->lost) return LOST;
    if (!extent(r,desc.width,desc.height) || *lookup(r,desc.id)) return INVALID;
    Buffer *b=malloc(sizeof(*b));
    if (!b) return OOM;
    *b=desc;
    if (pixels) {
        b->pixels=malloc(b->bytes);
        if (!b->pixels) { free(b); return OOM; }
        memcpy(b->pixels,pixels,b->bytes);
    } else {
        b->fd=fcntl(desc.fd,F_DUPFD_CLOEXEC,0);
        if (b->fd<0) { free(b); return INVALID; }
    }
    int rc=rebuild(r,b);
    if (rc) { release_buffer(r,b); return rc; }
    b->next=r->buffers;
    r->buffers=b;
    return OK;
}

int bleed_vk_import_shm(Renderer *r, uint64_t id, uint32_t w, uint32_t h, const uint8_t *pixels, size_t len) {
    if (!pixels || !extent(r,w,h) || len!=(uint64_t)w*h*4) return INVALID;
    return retain(r,(Buffer){.id=id,.width=w,.height=h,.bytes=len,.fd=-1},pixels);
}

int bleed_vk_import_dmabuf(Renderer *r, uint64_t id, uint32_t w, uint32_t h, uint32_t fourcc,
                           uint64_t mod, uint32_t usage, int fd, uint32_t stride, uint32_t offset, uint64_t bytes) {
    if (mod==DRM_FORMAT_MOD_INVALID || !r->dma) return MODIFIER;
    struct stat s;
    if (fd<0 || fstat(fd,&s) || s.st_size<=0) return INVALID;
    if (!bytes) bytes=s.st_size; // Wayland supplies no allocation size; include alignment padding.
    if (!extent(r,w,h) || stride<4*w || usage>2 || (uint64_t)(h-1)*stride+offset+4*w>bytes ||
        (uint64_t)s.st_size<bytes) return INVALID;
    return retain(r,(Buffer){.id=id,.width=w,.height=h,.fourcc=fourcc,.modifier=mod,.usage=usage,
                  .fd=fd,.stride=stride,.offset=offset,.bytes=bytes},NULL);
}

int bleed_vk_retire_buffer(Renderer *r, uint64_t id) {
    Buffer **slot=lookup(r,id);
    if (!*slot) return INVALID;
    if (r->dev) for (unsigned i=0;i<COUNT(r->frames);i++) TRY(wait_batch(r,&r->frames[i]));
    Buffer *b=*slot;
    *slot=b->next;
    release_buffer(r,b);
    return OK;
}

static Output *find_output(Renderer *r, uint64_t id) {
    for (Output *out=r->outputs;out;out=out->next) if (out->id==id) return out;
    return NULL;
}

// Only KMS targets are exported. Each front/back slot has a distinct output ID;
// Blood does not reuse it until the replacement atomic out-fence signals.
static int scanout_image(Renderer *r, Image *im, uint32_t w, uint32_t h, uint64_t mod) {
    VkImageDrmFormatModifierListCreateInfoEXT mods={ST(IMAGE_DRM_FORMAT_MODIFIER_LIST_CREATE_INFO_EXT),
        .drmFormatModifierCount=1,.pDrmFormatModifiers=&mod};
    VkExternalMemoryImageCreateInfo ext={ST(EXTERNAL_MEMORY_IMAGE_CREATE_INFO),.pNext=&mods,.handleTypes=DMA};
    VkImageCreateInfo ci={ST(IMAGE_CREATE_INFO),.pNext=&ext,.imageType=VK_IMAGE_TYPE_2D,
        .format=VK_FORMAT_B8G8R8A8_UNORM,.extent={w,h,1},.mipLevels=1,.arrayLayers=1,.samples=1,
        .tiling=TILING,.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT};
    VK(vkCreateImage(r->dev,&ci,NULL,&im->image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(r->dev,im->image,&req);
    VkMemoryDedicatedAllocateInfo dedicated={ST(MEMORY_DEDICATED_ALLOCATE_INFO),.image=im->image};
    VkExportMemoryAllocateInfo exp={ST(EXPORT_MEMORY_ALLOCATE_INFO),.pNext=&dedicated,.handleTypes=DMA};
    VkMemoryAllocateInfo ai={ST(MEMORY_ALLOCATE_INFO),.pNext=&exp,.allocationSize=req.size};
    TRY(memory_type(r,req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,&ai.memoryTypeIndex));
    VK(vkAllocateMemory(r->dev,&ai,NULL,&im->memory));
    VK(vkBindImageMemory(r->dev,im->image,im->memory,0));
    VkImageViewCreateInfo vi={ST(IMAGE_VIEW_CREATE_INFO),.image=im->image,.viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=ci.format,.subresourceRange=range};
    VK(vkCreateImageView(r->dev,&vi,NULL,&im->view));
    return OK;
}

int bleed_vk_scanout_fd(Renderer *r, uint64_t id, uint32_t w, uint32_t h, uint64_t mod,
                        uint32_t *stride, uint32_t *offset, int *fd) {
    if (r->lost) return LOST;
    if (!r->dma || mod==DRM_FORMAT_MOD_INVALID || !extent(r,w,h)) return MODIFIER;
    Output *out=find_output(r,id);
    if (!out) {
        out=calloc(1,sizeof(*out));
        if (!out) return OOM;
        out->id=id; out->next=r->outputs; r->outputs=out;
    }
    if (!out->scanout || out->width!=w || out->height!=h || out->modifier!=mod) {
        if (out->gpu.image) VK(vkQueueWaitIdle(r->queue));
        Image im={0};
        int rc=scanout_image(r,&im,w,h,mod);
        if (rc) { drop_image(r,&im); return rc; }
        drop_image(r,&out->gpu);
        out->gpu=im; out->width=w; out->height=h; out->modifier=mod;
        out->scanout=true; out->ready=false;
    }
    VkImageSubresource plane={.aspectMask=VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT};
    VkSubresourceLayout layout;
    vkGetImageSubresourceLayout(r->dev,out->gpu.image,&plane,&layout);
    if (layout.rowPitch>UINT32_MAX || layout.offset>UINT32_MAX) return INVALID;
    *stride=layout.rowPitch; *offset=layout.offset;
    VkMemoryGetFdInfoKHR get={ST(MEMORY_GET_FD_INFO_KHR),.memory=out->gpu.memory,.handleType=DMA};
    VK(FN(vkGetMemoryFdKHR)(r->dev,&get,fd));
    return OK;
}

// Duplicate the retained client dma-buf; no Vulkan queue operation or readback.
int bleed_vk_client_fd(Renderer *r, uint64_t id, uint32_t *stride, uint32_t *offset) {
    Buffer *b=*lookup(r,id);
    if (!b || b->fd<0) return -1;
    *stride=b->stride; *offset=b->offset;
    return fcntl(b->fd,F_DUPFD_CLOEXEC,0);
}

static int target(Renderer *r, const OutputDrawHeader *h, Output **result) {
    Output *out=find_output(r,h->output_id);
    if (!out) {
        out=calloc(1,sizeof(*out));
        if (!out) return OOM;
        out->id=h->output_id;
        out->next=r->outputs;
        r->outputs=out;
    }
    if (out->width!=h->width || out->height!=h->height) {
        if (out->gpu.image) VK(vkQueueWaitIdle(r->queue));
        Image next={0};
        int rc=image(r,&next,h->width,h->height,RGBA,VK_NULL_HANDLE,NULL);
        if (rc) { drop_image(r,&next); return rc; }
        drop_image(r,&out->gpu);
        out->gpu=next;
        out->width=h->width;
        out->height=h->height;
        out->ready=false;
    }
    *result=out;
    return OK;
}

typedef struct {
    uint32_t z;
    size_t index;
    Push push;
    Buffer *texture;
} Draw;

static int order(const void *a, const void *b) {
    const Draw *x=a, *y=b;
    if (x->z!=y->z) return x->z<y->z ? -1 : 1;
    return (x->index>y->index)-(x->index<y->index);
}

static Push quad(Output *out, int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t color) {
    float sx=2.f/out->width, sy=2.f/out->height;
    return (Push){.bounds={x*sx-1,y*sy-1,w*sx,h*sy},.uv={0,0,1,1},
        .tint={(color>>24)/255.f,((color>>16)&255)/255.f,((color>>8)&255)/255.f,(color&255)/255.f}};
}

static int draw(Renderer *r, Output *out, Draw *items, size_t n, int *fd) {
    Batch *b=&r->frames[r->frame];
    TRY(begin(r,b));
    VkCommandBuffer cmd=b->cmd;
    // Client acquire was already observed by the poller. Transfer each unique
    // foreign image once, even when it also appears in an overview thumbnail.
    for (Buffer *p=r->buffers;p;p=p->next) if (p->fd>=0 && p->used) {
        transition(cmd,p->gpu.image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_QUEUE_FAMILY_FOREIGN_EXT,r->family);
    }
    if (out->scanout && out->ready)
        transition(cmd,out->gpu.image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_QUEUE_FAMILY_FOREIGN_EXT,r->family);
    else transition(cmd,out->gpu.image,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,IGNORED,IGNORED);
    VkRenderingAttachmentInfo color={ST(RENDERING_ATTACHMENT_INFO),.imageView=out->gpu.view,
        .imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR,.storeOp=VK_ATTACHMENT_STORE_OP_STORE};
    VkRect2D area={.extent={out->width,out->height}};
    VkRenderingInfo info={ST(RENDERING_INFO),.renderArea=area,.layerCount=1,.colorAttachmentCount=1,.pColorAttachments=&color};
    vkCmdBeginRendering(cmd,&info);
    VkViewport vp={0,0,out->width,out->height,0,1};
    vkCmdSetViewport(cmd,0,1,&vp);
    vkCmdSetScissor(cmd,0,1,&area);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,out->scanout ? r->bgra : r->pipeline);
    VkDescriptorSet prev=VK_NULL_HANDLE;
    for (size_t i=0;i<n;i++) {
        Draw *d=&items[i];
        VkDescriptorSet set=d->texture ? d->texture->gpu.set : r->atlas.set;
        if (set!=prev) vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,r->layout,0,1,&set,0,NULL);
        prev=set;
        vkCmdPushConstants(cmd,r->layout,STAGES,0,sizeof(Push),&d->push);
        vkCmdDraw(cmd,4,1,0,0);
    }
    vkCmdEndRendering(cmd);
    if (out->scanout)
        transition(cmd,out->gpu.image,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,
                   r->family,VK_QUEUE_FAMILY_FOREIGN_EXT);
    else transition(cmd,out->gpu.image,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,IGNORED,IGNORED);
    for (Buffer *p=r->buffers;p;p=p->next) if (p->fd>=0 && p->used) {
        transition(cmd,p->gpu.image,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,
                   r->family,VK_QUEUE_FAMILY_FOREIGN_EXT);
    }
    TRY(submit(r,b,fd));
    r->frame=(r->frame+1)%COUNT(r->frames);
    out->ready=true;
    return OK;
}

int bleed_vk_submit_output(Renderer *r, const OutputDrawHeader *h, const DrawRect *rects, size_t nr,
                           const DrawQuad *quads, size_t nq, const HudGlyphQuad *glyphs, size_t ng, int *fd) {
    if (r->lost) return LOST;
    if (!extent(r,h->width,h->height) || nr!=h->rect_count || nq!=h->quad_count || ng!=h->glyph_count) return INVALID;
    for (Buffer *p=r->buffers;p;p=p->next) p->used=false;
    for (size_t i=0;i<nq;i++) {
        Buffer *p=*lookup(r,quads[i].buffer_id);
        if (!p || quads[i].opacity>255) return INVALID;
        p->used=true;
    }
    Output *out;
    TRY(target(r,h,&out));
    size_t n=nr+nq+ng;
    Draw *items=calloc(n ? n : 1,sizeof(*items));
    if (!items) return OOM;
    for (size_t i=0;i<nr;i++) {
        const DrawRect *v=&rects[i];
        items[i]=(Draw){v->z,i,quad(out,v->x,v->y,v->width,v->height,v->rgba8),NULL};
    }
    for (size_t i=0;i<nq;i++) {
        const DrawQuad *v=&quads[i];
        Push p=quad(out,v->x,v->y,v->width,v->height,0xffffff00|v->opacity);
        p.mode=1;
        items[nr+i]=(Draw){v->z,nr+i,p,*lookup(r,v->buffer_id)};
    }
    for (size_t i=0;i<ng;i++) {
        const HudGlyphQuad *v=&glyphs[i];
        uint32_t g=v->glyph_index<=126 ? v->glyph_index : '?';
        Push p=quad(out,v->x,v->y,v->width,v->height,v->rgba8);
        p.mode=2;
        p.uv[0]=(g%16)/16.f; p.uv[1]=(g/16)/8.f; p.uv[2]=1/16.f; p.uv[3]=1/8.f;
        items[nr+nq+i]=(Draw){v->z,nr+nq+i,p,NULL};
    }
    qsort(items,n,sizeof(*items),order);
    int rc=draw(r,out,items,n,fd);
    free(items);
    return rc;
}

// A GPU sync-file would signal before CPU copying/sealing. Signal a separate
// pollable eventfd only after the sealed memfd is complete (1=ready, 2=failed).
struct Capture {
    VkDevice dev;
    Batch batch;
    Staging staging;
    int event, memfd;
    size_t bytes;
};

static void drop_capture(Capture *c) {
    drop_staging(c->dev,&c->staging);
    drop_batch(c->dev,&c->batch);
    if (c->memfd>=0) close(c->memfd);
    if (c->event>=0) close(c->event);
    free(c);
}

static bool seal_capture(Capture *c) {
    VkMappedMemoryRange range={ST(MAPPED_MEMORY_RANGE),.memory=c->staging.memory,.size=VK_WHOLE_SIZE};
    if (vkWaitForFences(c->dev,1,&c->batch.fence,VK_TRUE,UINT64_MAX) ||
        vkInvalidateMappedMemoryRanges(c->dev,1,&range)) return false;
    size_t n=0;
    while (n<c->bytes) {
        ssize_t written=pwrite(c->memfd,(uint8_t *)c->staging.map+n,c->bytes-n,n);
        if (written<0 && errno==EINTR) continue;
        if (written<=0) return false;
        n+=written;
    }
    return fcntl(c->memfd,F_ADD_SEALS,F_SEAL_WRITE|F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL)==0;
}

static void finish_capture(Capture *c) {
    uint64_t value=seal_capture(c) ? 1 : 2;
    while (write(c->event,&value,sizeof(value))<0 && errno==EINTR) {}
    drop_capture(c);
}

static int copy_output(Renderer *r, Capture *c, Output *out, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    TRY(staging(r,&c->staging,c->bytes,true));
    TRY(begin(r,&c->batch));
    VkCommandBuffer cmd=c->batch.cmd;
    VkBufferImageCopy copy={.imageSubresource=layer,.imageOffset={(int32_t)x,(int32_t)y,0},.imageExtent={w,h,1}};
    vkCmdCopyImageToBuffer(cmd,out->gpu.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,c->staging.buffer,1,&copy);
    VkMemoryBarrier2 host={ST(MEMORY_BARRIER_2),.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT,
        .srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT,.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT,.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT};
    VkDependencyInfo dep={ST(DEPENDENCY_INFO),.memoryBarrierCount=1,.pMemoryBarriers=&host};
    vkCmdPipelineBarrier2(cmd,&dep);
    return submit(r,&c->batch,NULL);
}

int bleed_vk_capture_output(Renderer *r, uint64_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, int *event, int *memfd) {
    if (r->lost) return LOST;
    Output *out=find_output(r,id);
    if (!out || !out->ready || !w || !h || x>=out->width || y>=out->height || w>out->width-x || h>out->height-y) return READBACK;
    if (captures_full(r->captures)) return READBACK;
    Capture *c=calloc(1,sizeof(*c));
    if (!c) return OOM;
    c->dev=r->dev;
    c->bytes=(size_t)w*h*4;
    c->event=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
    c->memfd=memfd_create("bleed-rgba8",MFD_CLOEXEC|MFD_ALLOW_SEALING);
    *event=fcntl(c->event,F_DUPFD_CLOEXEC,0);
    *memfd=fcntl(c->memfd,F_DUPFD_CLOEXEC,0);
    int rc=(*event<0 || *memfd<0) ? READBACK : copy_output(r,c,out,x,y,w,h);
    if (!rc) { push_capture(r->captures,c); return OK; }
    if (*event>=0) close(*event);
    if (*memfd>=0) close(*memfd);
    drop_capture(c);
    return rc;
}

// Optional blocking consumer helpers, not used by the compositor's submit path.
void bleed_vk_close_fd(int fd) { if (fd>=0) close(fd); }

bool bleed_vk_poll(int fd, int timeout_ms) {
    struct pollfd p={.fd=fd,.events=POLLIN};
    return poll(&p,1,timeout_ms)==1 && (p.revents&POLLIN) && !(p.revents&POLLERR);
}

int bleed_vk_seals(int fd) { return fcntl(fd,F_GET_SEALS); }

int bleed_vk_read_capture(int fd, uint8_t *bytes, size_t len) {
    int seals=bleed_vk_seals(fd), required=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK;
    if (seals<0 || (seals&required)!=required) return READBACK;
    size_t n=0;
    while (n<len) {
        ssize_t count=pread(fd,bytes+n,len-n,n);
        if (count<0 && errno==EINTR) continue;
        if (count<=0) return READBACK;
        n+=count;
    }
    return OK;
}

uint64_t bleed_vk_render_node_rdev(Renderer *r) {
    struct stat s;
    return r->render_fd>=0 && !fstat(r->render_fd,&s) ? s.st_rdev : 0;
}

size_t bleed_vk_supported_dmabuf_modifiers(Renderer *r, uint32_t fourcc, uint64_t *out, size_t cap) {
    if (!r->dma) return 0;
    VkFormat format;
    switch (fourcc) {
        case DRM_FORMAT_XRGB8888: case DRM_FORMAT_ARGB8888: format=VK_FORMAT_B8G8R8A8_UNORM; break;
        case DRM_FORMAT_XBGR8888: case DRM_FORMAT_ABGR8888: format=RGBA; break;
        default: return 0;
    }
    VkDrmFormatModifierPropertiesListEXT list={ST(DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT)};
    VkFormatProperties2 p={ST(FORMAT_PROPERTIES_2),.pNext=&list};
    vkGetPhysicalDeviceFormatProperties2(r->gpu,format,&p);
    if (!cap) return list.drmFormatModifierCount;
    list.pDrmFormatModifierProperties=calloc(list.drmFormatModifierCount,sizeof(VkDrmFormatModifierPropertiesEXT));
    if (!list.pDrmFormatModifierProperties) return 0;
    vkGetPhysicalDeviceFormatProperties2(r->gpu,format,&p);
    size_t n=0;
    for (unsigned i=0;i<list.drmFormatModifierCount && n<cap;i++) {
        Buffer b={.modifier=list.pDrmFormatModifierProperties[i].drmFormatModifier,.usage=1};
        VkImageCreateInfo ci={ST(IMAGE_CREATE_INFO),.format=format,.imageType=VK_IMAGE_TYPE_2D,
                              .usage=VK_IMAGE_USAGE_SAMPLED_BIT};
        if (check_modifier(r,&b,&ci)==OK) out[n++]=b.modifier;
    }
    free(list.pDrmFormatModifierProperties);
    return n;
}

// The kernel keeps the point alive past handle destruction. Input fds are borrowed.
int bleed_vk_syncobj_arm_eventfd(Renderer *r, int timeline, uint64_t point) {
    int fd=r->render_fd;
    uint32_t obj;
    if (fd<0 || drmSyncobjFDToHandle(fd,timeline,&obj)) return -1;
    int ev=eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC);
    if (ev>=0 && drmSyncobjEventfd(fd,obj,point,ev,0)) { close(ev); ev=-1; }
    drmSyncobjDestroy(fd,obj);
    return ev;
}

int bleed_vk_syncobj_signal_from_syncfd(Renderer *r, int timeline, uint64_t point, int sync_fd) {
    int fd=r->render_fd, rc=-1;
    uint32_t dst, src;
    if (fd<0 || drmSyncobjFDToHandle(fd,timeline,&dst)) return -1;
    if (sync_fd<0) rc=drmSyncobjTimelineSignal(fd,&dst,&point,1);
    else if (!drmSyncobjCreate(fd,0,&src)) {
        if (!drmSyncobjImportSyncFile(fd,src,sync_fd)) rc=drmSyncobjTransfer(fd,dst,point,src,0,0);
        drmSyncobjDestroy(fd,src);
    }
    drmSyncobjDestroy(fd,dst);
    return rc ? -1 : 0;
}
