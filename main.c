#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <libproc.h>
#include <sys/sysctl.h>
#include <sys/proc_info.h>
#include <mach/mach_time.h>
#include "sysinfo.h"
#define MAX_THREADS 4096
#define MAX_PROC 2048
#define TOP_LINES 8

typedef struct time {
    uint64_t hr;
    uint64_t min;
    uint64_t sec;
} time_unit;

typedef struct process {
    char* name;
    char* path;
    pid_t pid;
    uint64_t mem;
    uint64_t virt_mem;
    double cpu;
    double gpu;
    int32_t threads;
    time_unit t;
} process_t;

void print_header(int width) {
    int used = printf(HEADER "%6s  %-24s  %6s  %6s  %9s  %11s  %4s  %9s  ",
        "PID", "NAME", "CPU%", "GPU%", "MEM", "VIRT", "THR", "TIME") - (int)strlen(HEADER);
    printf("%-*s" RESET "\n", width > used ? width - used : 4, "PATH");
}

void print_process(const process_t *p, int64_t RAM) {
    printf(CYAN "%6d" RESET "  " BOLD "%-24.24s" RESET "  %s%5.1f%%" RESET "  %s%5.1f%%" RESET "  %5.1f%%  " DIM "%8llu MB" RESET
           "  %4d  %03llu:%02llu:%02llu  " DIM "%s" RESET "\n",
        p->pid,
        p->name,
        cpu_colour(p->cpu), p->cpu,
        cpu_colour(p->gpu), p->gpu,
        p->mem * 100.0 / (RAM/1e6),
        p->virt_mem,
        p->threads,
        p->t.hr, p->t.min, p->t.sec,
        p->path);
}

time_unit convert_time(uint64_t total_ns) {
    uint64_t total_seconds = total_ns / 1000000000ULL;

    time_unit t = (time_unit) {};
    t.hr = total_seconds/3600;
    total_seconds %=3600;
    t.min = total_seconds/60;
    t.sec = total_seconds % 60;
    return t;
}

void print_time(int64_t total_ns) {
    time_unit t = convert_time(total_ns);
    printf(" %02llu:%02llu:%02llu ", t.hr, t.min, t.sec);
}

char* parse_proc_path(char* proc_name) {
    size_t len = strlen(proc_name);
    int idx = len-1;
    while (idx>-1) {
        if (proc_name[idx]=='/') {
            break;
        }
        idx--;
    }

    char* parsed_path = (char *) malloc(sizeof(char) * (len+1) - (idx+1));
    if (parsed_path==NULL) {
        return NULL;
    }
    memcpy(parsed_path, &proc_name[idx+1], len+1 - (idx+1));
    return parsed_path;
}

void sanitize(char *s) {
    for (; *s; s++) {
        if ((unsigned char)*s < 0x20 || *s == 0x7f) *s = '?';
    }
}

int get_proc_pathname(pid_t pid, char *proc_name) {
    return proc_pidpath(pid, proc_name, PROC_PIDPATHINFO_MAXSIZE);
}

int get_profiling_info(pid_t pid, process_t * p) {
    int ret;

    struct proc_taskinfo proc_info;
    ret = proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &proc_info, sizeof(struct proc_taskinfo));
    if (ret<=0) {
        return -1;
    }

    char proc_path[PROC_PIDPATHINFO_MAXSIZE];
    ret = get_proc_pathname(pid, proc_path);
    if (ret<=0) {
        return -1;
    }
    sanitize(proc_path);

    uint64_t tids[MAX_THREADS] = {0};
    struct proc_threadinfo thread_infos[MAX_THREADS];

    ret = proc_pidinfo(pid, PROC_PIDLISTTHREADS, 0, tids, MAX_THREADS*(sizeof(uint64_t)));
    if (ret<=0) {
        return -1;
    }

    int32_t thread_count = ret / sizeof(uint64_t);
    if (thread_count > MAX_THREADS) thread_count = MAX_THREADS;

    for (int i=0; i<thread_count; i++) {
        if (proc_pidinfo(pid, PROC_PIDTHREADINFO, tids[i], &thread_infos[i], sizeof(struct proc_threadinfo)) <= 0) {
            memset(&thread_infos[i], 0, sizeof(struct proc_threadinfo));
        }
    }

    char* proc_name = parse_proc_path(proc_path);
    if (proc_name==NULL) {
        return -1;
    }

    char* full_path = strdup(proc_path);
    if (full_path==NULL) {
        free(proc_name);
        return -1;
    }

    double total_cpu_usage=0;
    uint64_t total_time=0;

    for (int i = 0; i < thread_count; i++) {
        total_cpu_usage += thread_infos[i].pth_cpu_usage/10.0;
        total_time += thread_infos[i].pth_user_time + thread_infos[i].pth_system_time;
    }

    p->name     = proc_name;
    p->path     = full_path;
    p->pid      = pid;
    p->mem      = proc_info.pti_resident_size/1000000;
    p->virt_mem = proc_info.pti_virtual_size/1000000;
    p->cpu      = total_cpu_usage;
    p->gpu      = gpu_process_usage(pid);
    p->t        = convert_time(total_time);
    p->threads = thread_count;

    return 1;
};

int comp(const void *a, const void *b) {
    process_t *a1 = (process_t *) a, *b1 = (process_t *) b;
    if (a1->cpu ==b1->cpu) {
        return 0;
    }
    return (a1->cpu>b1->cpu) ? 1 :-1;
}

pid_t pids[MAX_PROC] = {0};
process_t process_info[MAX_PROC];
mach_timebase_info_data_t tb;

int wh = 24;
int ww = 80;
volatile sig_atomic_t resized = 1;
volatile sig_atomic_t quit = 0;
void handle_winch(int sig) {
    resized = 1;
}

void handle_int(int sig)
{
quit =1;
}

void print_totals(int nproc) {
    int threads = 0;
    for (int i = 0; i < nproc; i++) threads += process_info[i].threads;
    printf("Processes: %d   Threads: %d\n\n", nproc, threads);
}

static void restore_terminal(void) {

    printf("\033[?25h\033[?7h\033[?1049l");
    fflush(stdout);
}

int main(void) {
    setvbuf(stdout, NULL, _IOFBF, 1 << 16);
    mach_timebase_info(&tb);
    host = mach_host_self();

    struct sigaction sa_winch = {0};
    sa_winch.sa_handler = handle_winch;
    sigaction(SIGWINCH, &sa_winch, NULL);

    struct sigaction sa_int = {0};
    sa_int.sa_handler = handle_int;
    sigaction(SIGINT, &sa_int, NULL);

    int64_t RAM = get_system_ram();
    if (RAM <= 0) return 1;

    printf("\033[?1049h\033[?25l");
    fflush(stdout);
    atexit(restore_terminal);

    while (1) {
        if (quit) {
            return 0;
        }

        if (resized) {
            resized = 0;
            struct winsize ws;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
                wh = ws.ws_row;
                ww = ws.ws_col;
            }
        }

        update_gpu();
        int npids = proc_listallpids(pids, sizeof(pids));
        if (npids <= 0) return 1;

        int nproc = 0;
        for (int i = 0; i < npids; i++) {
            if (get_profiling_info(pids[i], &process_info[nproc]) != -1) nproc++;
        }
        if (mergesort(process_info, nproc, sizeof(process_t), comp) == -1) return 1;

        printf("\033[H\033[2J\033[?7l");
        print_machine();
        print_cpu();
        print_gpu();
        print_memory(RAM);
        print_totals(nproc);
        print_header(ww);
        for (int i = nproc-1; i >= 0 && i > nproc-1-(wh-TOP_LINES); i--) {
            print_process(&process_info[i], RAM);
        }
        printf("\033[?7h");
        fflush(stdout);

        for (int i = 0; i < nproc; i++) {
            free(process_info[i].name);
            free(process_info[i].path);
        }
        sleep(1);
    }
}
