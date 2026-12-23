# Toppy

This is a small version of `top` for macOS, written from scratch in a single C file. It shows the processes using the most CPU and refreshes every second.

<div align="center">
  <h3>Preview of Output</h3>
  <img src="assets/img1.png" alt="The program running in a terminal" width="600">
</div>


I wrote it to learn how macOS exposes process information. Linux has `/proc`, but macOS doesn't, so everything here comes from `libproc` and `sysctl`. Neither is documented very well, and most of what I know about them came from man pages and the SDK headers. My notes are in the comment at the top of `main.c`.

## Running it

You need a Mac with the Xcode command line tools installed.

```sh
make run
```

This compiles the program and starts it with `sudo`, so it will ask for your password. macOS only lets a normal user inspect their own processes, and `sudo` is what makes the system ones visible. It also works without `sudo`, but the list will be shorter:

```sh
gcc main.c -o main
./main
```

Ctrl+C quits.

## What the columns mean

| Column | Meaning |
|---|---|
| PID | The process ID |
| CPU% | CPU use added up across the process's threads, where 100% is one full core |
| MEM | Resident memory as a percentage of the RAM in your Mac |
| VIRT | The virtual address space the process has reserved |
| THR | The number of threads |
| TIME | CPU time used by the threads that are still alive, as hours:minutes:seconds |
| NAME | The name of the executable |

CPU% is green below 10%, yellow from 10%, and red from 50%.

VIRT looks alarming on Apple Silicon, where even tiny processes show around 420 GB. That is reserved address space and not memory in use.

## How it works

Each refresh starts with `proc_listallpids`, which returns the ID of every process. For each one, `proc_pidinfo` gives the memory figures and the list of threads, and then the CPU use and running time of each thread. The program adds those up, sorts the processes by CPU, and prints as many rows as the window can fit.

The whole frame is buffered and written in one go, which keeps the screen from flickering. When the window is resized, the terminal sends a `SIGWINCH` signal and the program redraws at the new height.

## Known differences from the real top

The CPU figures won't match Apple's `top` exactly. This program reads the kernel's own running average for each thread, while `top` measures how much CPU time was used between two samples.