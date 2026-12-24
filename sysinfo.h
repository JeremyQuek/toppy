#ifndef SYSINFO_H
#define SYSINFO_H

#include <stdint.h>
#include <mach/mach.h>

#define RESET  "\033[0m"
#define BOLD   "\033[1m"
#define DIM    "\033[2m"
#define RED    "\033[31m"
#define GREEN  "\033[32m"
#define YELLOW "\033[33m"
#define CYAN   "\033[36m"
#define HEADER "\033[30;42m"

extern mach_port_t host;

const char *cpu_colour(double cpu);

int64_t  get_system_ram(void);
double   get_cpu_usage(void);
uint64_t get_mem_used(void);
uint64_t get_swap_used(void);
long     get_uptime(void);

void print_machine(void);
void print_cpu(void);
void print_memory(int64_t RAM);
void update_gpu(void);
double gpu_process_usage(int pid);
void print_gpu(void);

#endif
