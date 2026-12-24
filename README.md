# Toppy

Toppy is a small `top` for macOS, written in C. It shows which processes are using your CPU and refreshes every second.

<div align="center">
  <h3>Preview of Output</h3>
  <img src="assets/img3.png" alt="The program running in a terminal" width="600">
</div>

I mainly wrote it to learn macOS system libraries, and to get in the spirit of system programming.Linux has `/proc`, where you can read all of this from text files. On Macs, most of this information is obtained from less-than well documented C libraries. 

## Running it

```sh
make run
```

Or install it so you can just type `toppy`, without `sudo`:

```sh
make install
```

`proc_pidinfo()` only works on your own processes unless you're root, so `make install` copies the binary to `/usr/local/bin` as setuid root, the same way `/usr/bin/top` is. `make uninstall` removes it.

> [!WARNING]
> The installed binary always runs as root and reads every process on your machine, for any user who starts it. Know what this means for your device and read through the code before you install it.

</br>

## Darwin XNU Documentation (Profiling libs)

While Macos itself is propretary, XNU, the macOS kernel, is open source, so the other side of each call is there to read.

Apple's archive dev page https://developer.apple.com/library/archive/documentation provides some useful man pages for functions like `sysctl()`, how to obtain MIBs and the layout of custom structs.

Other less documentated APIS like `libproc.h` and `proc_info.h` had to be engineered from reading their source `.h` files from pages such a https://github.com/phracker/MacOSX-SDKs.

### sysctl.h

`sysctl` reads system settings. Each setting has an address made of numbers, called a MIB. The first flag is a category and the second is an nested option flag inside it, so installed RAM is `HW_MEMSIZE` under `CTL_HW`:

```c
int mib[2] = {CTL_HW, HW_MEMSIZE};
uint64_t ram;
size_t len = sizeof(ram);
sysctl(mib, 2, &ram, &len, NULL, 0);
```

### libproc.h and sys/proc_info.h

Process details come from proc_pidinfo:
```c
int proc_pidinfo(int pid, int flavor, uint64_t arg, void *buffer, int buffersize);
```
The annoying part about this is that the function itself is a thin wrapper around a private system call, __proc_info, which itself only passes information through a buffer that is only a void *buf.

The header documentation does little to hand hold you (https://github.com/phracker/MacOSX-SDKs/blob/master/MacOSX10.8.sdk/usr/include/sys/proc_info.h)

As it turns out `*void buffer`'s type is determined by a single switch called the flavor. And, you just have to hand-match the flag names to their structs from `<sys/proc_info.h>`, E.g The macro `PROC_PIDTASKALLINFO` fills a struct `proc_taskallinfo`, `PROC_PIDTASKINFO` fills a struct `proc_taskinfo`. 

### signal.h

The hardest part was signal catching. When the window changes size, the kernel sends a `SIGWINCH` signal. This is useful for formatting prints so they don't spill over. But, the [`sigaction` man page](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/sigaction.2.html) lists that a default action for the   `SIGWINCH` signal was a "discard".

It means that a program must register a custom handler `struct sigaction` and passing it to `sigaction()`, so you can detect it.

I read through the page to learn how to register a custom handler, by filling in a `struct sigaction` with a handler function and passing it to `sigaction()`.

```c

struct sigaction {
    union {
        void (*__sa_handler)(int);
        void (*__sa_sigaction)(int, struct __siginfo *, void *);
    } __sigaction_u;      /* signal handler */
    int      sa_flags;    /* see signal options below */
    sigset_t sa_mask;     /* signal mask to apply */
};

#define sa_handler      __sigaction_u.__sa_handler
#define sa_sigaction    __sigaction_u.__sa_sigaction

int sigaction(int sig, const struct sigaction *restrict act,
              struct sigaction *restrict oact);
```

A signal can also arrive while the program is stuck in a system call like `read()`. In that case the call may fail with `EINTR`, unless you set the `SA_RESTART` flag to have it restarted. Without that flag, a resize can wake a program up early, so it redraws straight away instead of waiting for the next one-second refresh.
