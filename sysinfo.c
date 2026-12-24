#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>
#include <string.h>
#include <sys/sysctl.h>
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include "sysinfo.h"

mach_port_t host;

const char *cpu_colour(double cpu) {
    if (cpu >= 50) return RED;
    if (cpu >= 10) return YELLOW;
    return GREEN;
}

int64_t get_system_ram(void) {
    int mib[2];
    uint64_t RAM=0;
    size_t len;

    mib[0] = CTL_HW;
    mib[1] = HW_MEMSIZE;
    len = sizeof(RAM);
    int ret = sysctl(mib, 2, &RAM, &len, NULL, 0);
    if (ret<0) return -1;

    return RAM;
}

double get_cpu_usage(void) {
    static natural_t prev[CPU_STATE_MAX];
    host_cpu_load_info_data_t info;
    mach_msg_type_number_t n = HOST_CPU_LOAD_INFO_COUNT;
    if (host_statistics(host, HOST_CPU_LOAD_INFO, (host_info_t)&info, &n) != KERN_SUCCESS) return 0;

    uint64_t total = 0, idle = 0;
    for (int i = 0; i < CPU_STATE_MAX; i++) {
        natural_t delta = info.cpu_ticks[i] - prev[i];
        prev[i] = info.cpu_ticks[i];
        total += delta;
        if (i == CPU_STATE_IDLE) idle = delta;
    }
    return total ? 100.0 * (total - idle) / total : 0;
}

uint64_t get_mem_used(void) {
    vm_statistics64_data_t vm;
    vm_size_t page;
    mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
    if (host_page_size(host, &page) != KERN_SUCCESS) return 0;
    if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &n) != KERN_SUCCESS) return 0;

    uint64_t pages = (uint64_t)vm.internal_page_count - vm.purgeable_count
                   + vm.wire_count + vm.compressor_page_count;
    return pages * page;
}

uint64_t get_swap_used(void) {
    int mib[2] = {CTL_VM, VM_SWAPUSAGE};
    struct xsw_usage swap;
    size_t len = sizeof(swap);
    if (sysctl(mib, 2, &swap, &len, NULL, 0) != 0) return 0;
    return swap.xsu_used;
}

long get_uptime(void) {
    int mib[2] = {CTL_KERN, KERN_BOOTTIME};
    struct timeval boot;
    size_t len = sizeof(boot);
    if (sysctl(mib, 2, &boot, &len, NULL, 0) != 0) return 0;
    return (long)(time(NULL) - boot.tv_sec);
}

#define SPARK_LEN 24

static const char *mem_colour(double pct) {
    if (pct >= 90) return RED;
    if (pct >= 70) return YELLOW;
    return GREEN;
}

static void print_spark(const double *hist, int n, int head) {
    static const char *ticks[] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
    for (int i = 0; i < SPARK_LEN - n; i++) putchar(' ');
    for (int i = 0; i < n; i++) {
        double v = hist[(head + i) % SPARK_LEN];
        int t = (int)(v / 100.0 * 7 + 0.5);
        if (t > 7) t = 7;
        if (t < 0) t = 0;
        printf("%s%s" RESET, cpu_colour(v), ticks[t]);
    }
}

void print_machine(void) {
    static int brand_mib[CTL_MAXNAME];
    static size_t brand_miblen = 0;
    if (brand_miblen == 0) {
        brand_miblen = CTL_MAXNAME;
        if (sysctlnametomib("machdep.cpu.brand_string", brand_mib, &brand_miblen) != 0) brand_miblen = 0;
    }

    char name[128] = "Unknown CPU";
    int cores = 0;
    size_t len = sizeof(name);
    if (brand_miblen) sysctl(brand_mib, (u_int)brand_miblen, name, &len, NULL, 0);
    int ncpu_mib[2] = {CTL_HW, HW_NCPU};
    len = sizeof(cores);
    sysctl(ncpu_mib, 2, &cores, &len, NULL, 0);

    long up = get_uptime();
    printf(BOLD "%s" RESET DIM " · " RESET "%d cores" DIM " · up " RESET "%ldd %02ld:%02ld\n",
        name, cores, up/86400, up%86400/3600, up%3600/60);
}

void print_cpu(void) {
    static double hist[SPARK_LEN];
    static int head = 0, n = 0;

    double cpu = get_cpu_usage();
    hist[(head + n) % SPARK_LEN] = cpu;
    if (n < SPARK_LEN) n++;
    else head = (head + 1) % SPARK_LEN;

    double load[3] = {0};
    getloadavg(load, 3);
    printf(DIM "cpu  " RESET "%s" BOLD "%5.1f%%" RESET "  ", cpu_colour(cpu), cpu);
    print_spark(hist, n, head);
    printf(DIM "   load " RESET "%.2f %.2f %.2f\n", load[0], load[1], load[2]);
}

void print_memory(int64_t RAM) {
    double gb = (double)(1ULL << 30);
    double used = get_mem_used() / gb, total = RAM / gb;
    double pct = total > 0 ? 100.0 * used / total : 0;
    printf(DIM "mem  " RESET "%s" BOLD "%5.1f%%" RESET "  %.1f" DIM " of " RESET "%.1f GB"
           DIM "   swap " RESET "%.1f GB\n",
        mem_colour(pct), pct, used, total, get_swap_used() / gb);
}

#define GPU_MAX_PID 100000

static uint64_t gpu_ns[GPU_MAX_PID], gpu_prev_ns[GPU_MAX_PID];
static uint64_t gpu_elapsed = 0, gpu_last = 0;
static double gpu_total = 0;
static long gpu_cores = 0;
static char gpu_model[64] = "GPU";

static long long cf_ll(CFTypeRef v) {
    long long x = 0;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)v, kCFNumberLongLongType, &x);
    return x;
}

static void read_accelerator(io_registry_entry_t acc) {
    CFMutableDictionaryRef props = NULL;
    if (IORegistryEntryCreateCFProperties(acc, &props, kCFAllocatorDefault, 0) != KERN_SUCCESS || !props) return;
    CFTypeRef perf = CFDictionaryGetValue(props, CFSTR("PerformanceStatistics"));
    if (perf && CFGetTypeID(perf) == CFDictionaryGetTypeID())
        gpu_total = cf_ll(CFDictionaryGetValue((CFDictionaryRef)perf, CFSTR("Device Utilization %")));
    CFTypeRef model = CFDictionaryGetValue(props, CFSTR("model"));
    if (model && CFGetTypeID(model) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)model, gpu_model, sizeof(gpu_model), kCFStringEncodingUTF8);
    gpu_cores = cf_ll(CFDictionaryGetValue(props, CFSTR("gpu-core-count")));
    CFRelease(props);
}

static void read_client(io_registry_entry_t c) {
    CFTypeRef creator = IORegistryEntryCreateCFProperty(c, CFSTR("IOUserClientCreator"), kCFAllocatorDefault, 0);
    CFTypeRef usage = IORegistryEntryCreateCFProperty(c, CFSTR("AppUsage"), kCFAllocatorDefault, 0);
    char buf[128];
    int pid = -1;
    if (creator && CFGetTypeID(creator) == CFStringGetTypeID() &&
        CFStringGetCString((CFStringRef)creator, buf, sizeof(buf), kCFStringEncodingUTF8))
        sscanf(buf, "pid %d", &pid);
    if (pid >= 0 && pid < GPU_MAX_PID && usage && CFGetTypeID(usage) == CFArrayGetTypeID()) {
        CFIndex n = CFArrayGetCount((CFArrayRef)usage);
        for (CFIndex i = 0; i < n; i++) {
            CFTypeRef d = CFArrayGetValueAtIndex((CFArrayRef)usage, i);
            if (d && CFGetTypeID(d) == CFDictionaryGetTypeID())
                gpu_ns[pid] += (uint64_t)cf_ll(CFDictionaryGetValue((CFDictionaryRef)d, CFSTR("accumulatedGPUTime")));
        }
    }
    if (creator) CFRelease(creator);
    if (usage) CFRelease(usage);
}

void update_gpu(void) {
    memcpy(gpu_prev_ns, gpu_ns, sizeof(gpu_ns));
    memset(gpu_ns, 0, sizeof(gpu_ns));

    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    gpu_elapsed = gpu_last ? now - gpu_last : 0;
    gpu_last = now;

    io_iterator_t it;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &it) != KERN_SUCCESS) return;
    io_registry_entry_t acc;
    while ((acc = IOIteratorNext(it))) {
        read_accelerator(acc);
        io_iterator_t kids;
        if (IORegistryEntryGetChildIterator(acc, kIOServicePlane, &kids) == KERN_SUCCESS) {
            io_registry_entry_t c;
            while ((c = IOIteratorNext(kids))) {
                read_client(c);
                IOObjectRelease(c);
            }
            IOObjectRelease(kids);
        }
        IOObjectRelease(acc);
    }
    IOObjectRelease(it);
}

double gpu_process_usage(int pid) {
    if (pid < 0 || pid >= GPU_MAX_PID || !gpu_elapsed) return 0;
    if (gpu_ns[pid] <= gpu_prev_ns[pid]) return 0;
    double pct = 100.0 * (gpu_ns[pid] - gpu_prev_ns[pid]) / gpu_elapsed;
    return pct > 100 ? 100 : pct;
}

void print_gpu(void) {
    static double hist[SPARK_LEN];
    static int head = 0, n = 0;

    hist[(head + n) % SPARK_LEN] = gpu_total;
    if (n < SPARK_LEN) n++;
    else head = (head + 1) % SPARK_LEN;

    printf(DIM "gpu  " RESET "%s" BOLD "%5.1f%%" RESET "  ", cpu_colour(gpu_total), gpu_total);
    print_spark(hist, n, head);
    printf(DIM "   " RESET "%s" DIM " · " RESET "%ld cores\n", gpu_model, gpu_cores);
}
