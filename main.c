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
#define TOP_LINES 7


/*
 * sys/sysctl.h
 *
 * See https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man3/sysctl.3.html
 * 
 * int sysctl(int *name, u_int namelen, void *oldp, size_t *oldlenp,
 *            void *newp, size_t newlen);
 *
 * The information is copied into the buffer specified by oldp. The size of
 * the buffer is given by the location specified by oldlenp before the call,
 * and that location gives the amount of data copied after a successful call
 * and after a call that returns with the error code ENOMEM. If the amount
 * of data available is greater than the size of the buffer supplied, the
 * call supplies as much data as fits in the buffer provided and returns
 * with the error code ENOMEM. If the old value is not desired, oldp and
 * oldlenp should be set to NULL.
 *
 * The top level names are defined with a CTL_ prefix in <sys/sysctl.h>, and
 * are as follows. The next and subsequent levels down are found in the
 * include files listed here, and described in separate sections below.
 *
 *     Name           Next level names    Description
 *     CTL_DEBUG      sys/sysctl.h        Debugging
 *     CTL_VFS        sys/mount.h         File system
 *     CTL_HW         sys/sysctl.h        Generic CPU, I/O
 *     CTL_KERN       sys/sysctl.h        High kernel limits
 *     CTL_MACHDEP    sys/sysctl.h        Machine dependent
 *     CTL_NET        sys/socket.h        Networking
 *     CTL_USER       sys/sysctl.h        User-level
 *     CTL_VM         sys/resources.h     Virtual memory (struct loadavg)
 *     CTL_VM         sys/vmmeter.h       Virtual memory (struct vmtotal)
 *
 * For example, the following retrieves the maximum number of processes
 * allowed in the system:
 *
 *     int mib[2], maxproc;
 *     size_t len;
 *
 *     mib[0] = CTL_KERN;
 *     mib[1] = KERN_MAXPROC;
 *     len = sizeof(maxproc);
 *     sysctl(mib, 2, &maxproc, &len, NULL, 0);
 *
 *
 * libproc.h
 *
 * See: https://github.com/apple-oss-distributions/xnu/blob/main/libsyscall/wrappers/libproc/libproc.h
 *
 * int proc_listallpids(void *buffer, int buffersize);
 * int proc_pidpath(int pid, void *buffer, uint32_t buffersize);
 * int proc_pidinfo(int pid, int flavor, uint64_t arg, void *buffer, int buffersize);
 *
 *
 * sys/proc_info.h
 *
 * See: https://github.com/apple-oss-distributions/xnu/blob/main/bsd/sys/proc_info.h
 *
 * struct proc_taskallinfo {
 *     struct proc_bsdinfo   pbsd;
 *     struct proc_taskinfo  ptinfo;
 * };
 *
 * struct proc_bsdinfo {
 *     uint32_t  pbi_flags;               // 64bit; emulated etc
 *     uint32_t  pbi_status;
 *     uint32_t  pbi_xstatus;
 *     uint32_t  pbi_pid;
 *     uint32_t  pbi_ppid;
 *     uid_t     pbi_uid;
 *     gid_t     pbi_gid;
 *     uid_t     pbi_ruid;
 *     gid_t     pbi_rgid;
 *     uid_t     pbi_svuid;
 *     gid_t     pbi_svgid;
 *     uint32_t  rfu_1;                   // reserved
 *     char      pbi_comm[MAXCOMLEN];
 *     char      pbi_name[2*MAXCOMLEN];   // empty if no name is registered
 *     uint32_t  pbi_nfiles;
 *     uint32_t  pbi_pgid;
 *     uint32_t  pbi_pjobc;
 *     uint32_t  e_tdev;                  // controlling tty dev
 *     uint32_t  e_tpgid;                 // tty process group id
 *     int32_t   pbi_nice;
 *     uint64_t  pbi_start_tvsec;
 *     uint64_t  pbi_start_tvusec;
 * };
 *
 * struct proc_threadinfo {
 *     uint64_t  pth_user_time;           // user run time
 *     uint64_t  pth_system_time;         // system run time
 *     int32_t   pth_cpu_usage;           // scaled cpu usage percentage
 *     int32_t   pth_policy;              // scheduling policy in effect
 *     int32_t   pth_run_state;           // run state (see below)
 *     int32_t   pth_flags;               // various flags (see below)
 *     int32_t   pth_sleep_time;          // number of seconds that thread
 *     int32_t   pth_curpri;              // cur priority
 *     int32_t   pth_priority;            // priority
 *     int32_t   pth_maxpriority;         // max priority
 *     char      pth_name[MAXTHREADNAMESIZE];  // thread name, if any
 * };
 *
 * struct proc_taskinfo {
 *     uint64_t  pti_virtual_size;        // virtual memory size (bytes)
 *     uint64_t  pti_resident_size;       // resident memory size (bytes)
 *     uint64_t  pti_total_user;          // total time
 *     uint64_t  pti_total_system;
 *     uint64_t  pti_threads_user;        // existing threads only
 *     uint64_t  pti_threads_system;
 *     int32_t   pti_policy;              // default policy for new threads
 *     int32_t   pti_faults;              // number of page faults
 *     int32_t   pti_pageins;             // number of actual pageins
 *     int32_t   pti_cow_faults;          // number of copy-on-write faults
 *     int32_t   pti_messages_sent;       // number of messages sent
 *     int32_t   pti_messages_received;   // number of messages received
 *     int32_t   pti_syscalls_mach;       // number of mach system calls
 *     int32_t   pti_syscalls_unix;       // number of unix system calls
 *     int32_t   pti_csw;                 // number of context switches
 *     int32_t   pti_threadnum;           // number of threads in the task
 *     int32_t   pti_numrunning;          // number of running threads
 *     int32_t   pti_priority;            // task priority
 * };
 *
 *
 * mach/mach_time.h
 *
 * See: https://github.com/apple-oss-distributions/xnu/blob/main/osfmk/mach/mach_time.h
 *
 * kern_return_t mach_timebase_info(mach_timebase_info_t info);
 * uint64_t      mach_absolute_time(void);
 * 
 * 
 * 
 * <signal.h>
 * 
 * See: https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/sigaction.2.html
 * 
 * struct  sigaction {
 *         union {
 *                    void    (*__sa_handler)(int);
 *                    void    (*__sa_sigaction)(int, struct __siginfo *, void *);
 *            } __sigaction_u;                 signal handler 
 *            int     sa_flags;               see signal options below 
 *            sigset_t sa_mask;                signal mask to apply 
 *   };
 *
 *   #define sa_handler      __sigaction_u.__sa_handler
 *   #define sa_sigaction    __sigaction_u.__sa_sigaction
 *
 */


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
    int32_t threads;
    time_unit t;
} process_t;


void print_header(int width) {
    int used = printf(HEADER "%6s  %-24s  %6s  %9s  %11s  %4s  %9s  ",
        "PID", "NAME", "CPU%", "MEM", "VIRT", "THR", "TIME") - (int)strlen(HEADER);
    printf("%-*s" RESET "\n", width > used ? width - used : 4, "PATH");
}

void print_process(const process_t *p, int64_t RAM) {
    printf(CYAN "%6d" RESET "  " BOLD "%-24.24s" RESET "  %s%5.1f%%" RESET "  %5.1f%%  " DIM "%8llu MB" RESET
           "  %4d  %03llu:%02llu:%02llu  " DIM "%s" RESET "\n",
        p->pid,
        p->name,
        cpu_colour(p->cpu), p->cpu,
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
    
    char* parsed_path = (char *) malloc(sizeof(char) * (len+1) - (idx+1)); //null terminator to idx +1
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

    // Get all proc info
    struct proc_taskinfo proc_info;
    ret = proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &proc_info, sizeof(struct proc_taskinfo));
    if (ret<=0) {
        return -1;
    }

    // Get proc path
    char proc_path[PROC_PIDPATHINFO_MAXSIZE];
    ret = get_proc_pathname(pid, proc_path);
    if (ret<=0) {
        return -1;
    }
    sanitize(proc_path);

    // Get thread ids
    uint64_t tids[MAX_THREADS] = {0};
    struct proc_threadinfo thread_infos[MAX_THREADS];

    ret = proc_pidinfo(pid, PROC_PIDLISTTHREADS, 0, tids, MAX_THREADS*(sizeof(uint64_t)));
    if (ret<=0) {
        return -1;
    }

    // Thread count
    int32_t thread_count = ret / sizeof(uint64_t);
    if (thread_count > MAX_THREADS) thread_count = MAX_THREADS;

    // Get thread profiles
    for (int i=0; i<thread_count; i++) {
        if (proc_pidinfo(pid, PROC_PIDTHREADINFO, tids[i], &thread_infos[i], sizeof(struct proc_threadinfo)) <= 0) {
            memset(&thread_infos[i], 0, sizeof(struct proc_threadinfo)); // thread exited
        }
    }

    // Get path name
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

    // // Print thread profiles
    // printf("\nProcess Name: %s, Process ID: %d\n", proc_name, pid);
    // printf("\nMem Usage: %llu MB, Total Virt Mem: %llu MB\n", proc_info.pti_resident_size/1000000, proc_info.pti_virtual_size/1000000);
    // printf("Thread Count: %d, Threads Infos\n", thread_count);

    // for (int i=0;i<thread_count;i++) {
    //     struct proc_threadinfo cur_thread = thread_infos[i];
    //     printf("Tid: %llu, CPU Usage: %f, Time:", 
    //     tids[i], 
    //     cur_thread.pth_cpu_usage/10.0);
    //     print_time(cur_thread.pth_user_time + cur_thread.pth_system_time);
    //     printf("\n");

    //     total_cpu_usage+=cur_thread.pth_cpu_usage/10.0;
    //     total_time+=cur_thread.pth_user_time + cur_thread.pth_system_time;
    // }
    // printf("\n");

    for (int i = 0; i < thread_count; i++) {
        total_cpu_usage += thread_infos[i].pth_cpu_usage/10.0;
        total_time += thread_infos[i].pth_user_time + thread_infos[i].pth_system_time;
    }

    p->name     = proc_name;
    p->path     = full_path;
    p->pid      = pid;
    p->mem      = proc_info.pti_resident_size/1000000;  // MB
    p->virt_mem = proc_info.pti_virtual_size/1000000;   // MB
    p->cpu      = total_cpu_usage;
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

    while (1) {
        if (quit) {
            printf("\033[2J\033[H");
            return 1;
        }

        if (resized) {
            resized = 0;
            struct winsize ws;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
                wh = ws.ws_row;
                ww = ws.ws_col;
            }
        }

        int npids = proc_listallpids(pids, sizeof(pids));
        if (npids <= 0) return 1;

        int nproc = 0;
        for (int i = 0; i < npids; i++) {
            if (get_profiling_info(pids[i], &process_info[nproc]) != -1) nproc++;
        }
        if (mergesort(process_info, nproc, sizeof(process_t), comp) == -1) return 1;

        printf("\033[2J\033[H\033[?7l");
        print_machine();
        print_cpu();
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
