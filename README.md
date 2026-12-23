# Toppy

Toppy is a small `top` for macOS, written in C. It shows which processes are using your CPU and refreshes every second.

<div align="center">
  <h3>Preview of Output</h3>
  <img src="assets/img3.png" alt="The program running in a terminal" width="600">
</div>

I wrote it to learn how macOS exposes process information. Linux has `/proc`, where you can read all of this from text files. On macOS you have to ask the kernel through C calls, and few of them are well documented.

## Running it


```sh
make run
```

## Darwin XNU Documentation

The man pages cover the older BSD calls well. For the rest I read the SDK headers, where the structs show what the kernel can tell you. XNU, the macOS kernel, is also open source, so the other side of each call is there to read.

### sysctl

`sysctl` reads system settings. Each setting has an address made of numbers, called a MIB. The first number is a category and the second is an entry inside it, so installed RAM is `HW_MEMSIZE` under `CTL_HW`:

```c
int mib[2] = {CTL_HW, HW_MEMSIZE};
uint64_t ram;
size_t len = sizeof(ram);
sysctl(mib, 2, &ram, &len, NULL, 0);
```

### libproc

Process details come from `proc_pidinfo`, a thin wrapper around a system call named `proc_info`. You pass it a "flavor", which decides what you get back. One flavor returns a process's memory use, another lists its threads, and a third describes a single thread.

## How it works

Every second, Toppy lists all the processes and asks the kernel about each one. It adds up the CPU use of their threads, sorts the results, and prints as many as fit in the window.

Each frame is written to the terminal in one go, so the screen doesn't flicker. When you resize the window, the kernel sends a `SIGWINCH` signal and Toppy redraws to fit.
