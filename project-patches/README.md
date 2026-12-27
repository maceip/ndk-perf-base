# Changes for other projects

Speedups written for open source projects that run Linux or Windows programs on Android. They are patches to apply to a copy of each project. None of them has been sent to its authors.

## TAWC

Six patches for [`tawcroot`](https://github.com/wmww/tawc), made against commit `dbbb002`:

1. Each folder of a path is checked once instead of on every call.
2. A program start skips needless work on its title.
3. Tests for the first patch.
4. Tests that match the first patch's fewer kernel calls.
5. Common file calls in ordinary folders take a short way.
6. A program start receives the view of the file system instead of looking it up again.

```sh
git am /path/to/project-patches/tawc/*.patch
```

Patches 1 and 2 were measured on a Pixel 11 Pro XL. These are medians in ms of 21 alternating runs, pinned to CPU 5, in the adb shell and not in an app:

| Command | No engine | Before | Patch 1 | Patches 1 and 2 |
| --- | ---: | ---: | ---: | ---: |
| `git status`, 2,000 files, one thread | 36.47 | 112.33 | 81.05 | 83.84 |
| `git status`, 2,000 files, default threads | 45.43 | 193.22 | 96.10 | 105.62 |
| `ls -lR` of the Python library | 31.25 | 75.02 | 65.52 | 67.66 |
| `tar` of the Python library to `/dev/null` | 13.96 | 81.76 | 75.44 | 75.80 |
| 50 program starts in `bash` | 128.78 | 254.35 | 251.81 | 233.62 |
| One program start | 2.21 | 8.18 | 7.93 | 7.89 |

With all six patches, 1,083 of TAWC's tests pass on the phone, and the same 9 fail as without them.

**Patches 5 and 6 haven't been timed on a phone.** In a Linux virtual machine on a Mac, with all six patches, a static program starts in 140 µs instead of 195 (56 without an engine), a dynamic one in 210 instead of 265 (84), and all 1,103 tests pass.

The patches are under TAWC's MIT licence, in `tawc/LICENSE.MIT`.

## BionicX

Two patches for [BionicX](https://github.com/taowen/bionicx), made against commit `7bc2dd9`. The first makes its X server faster: image uploads no longer wait for the drawing thread, text copies only its own area instead of the whole window, and many points are drawn as one fill. The second makes each program start do less: it rewrites `resolv.conf` only when the servers change, touches less memory and looks up paths faster.

The phone was disconnected after 2 of 8 rounds, so these times for the first patch are preliminary. They are from BionicX's server in a test app on a Pixel 11 Pro XL, in ms for rounds 1 and 2:

| Request | Before | After |
| --- | ---: | ---: |
| 24 lines of text | 221 / 190 | 3.3 / 3.3 |
| One text label | 1.64 / 1.65 | 0.10 / 0.07 |
| 200 points | 9.9 / 19.4 | 0.78 / 0.87 |
| 1280x720 image, the client's wait only | 12.0 / 5.2 | 2.3 / 2.3 |

Requests that the patch doesn't touch also came out 1.5 to 4 times faster in these rounds, so only the gain for text is clearly larger than the noise.

On the phone, pixels match the original in 4,000 random requests. Programs that start with the second patch give the same output as before in a script of ordinary commands. BionicX's own runtime test passes with and without the patches in a Linux virtual machine, where it's meant to run; compiler warnings had to be allowed for both.

The second patch hasn't been timed yet, so no speedup is claimed for it. Real desktop apps haven't been run with either.

The patches are under BionicX's licence, in `bionicx/LICENSE`.

## android-on-linux

Two patches for [android-on-linux](https://github.com/Meapri/android-on-linux), made against commit `bf2c883`. **They work on a phone, but haven't been timed yet.** On a Pixel 11 Pro XL, five runs of the same work gave the same output with and without them, under the system call limits that Android has for apps: file commands, `tar`, `git`, Python with threads and signals, compiling with `gcc`, and pipelines.

They are meant to make every program start cheaper:

- The supervisor no longer stops each process and thread on its way out. Nothing used that stop.
- Programs no longer load `libdl.so.2`, which has been empty since glibc 2.34. There is a fallback for older versions.
- About 95 symbol lookups per start use one scan of the symbol tables, and fall back to `dlsym`.

On a Mac they build, `make check` passes, and `pytest` has the same 44 failures and 1 error with and without them.

The patches are under the project's MIT licence, in `android-on-linux/LICENSE`.

## DroidNative

Three patches for [DroidNative's engine](https://github.com/DroidNative/proot), its version of PRoot, made against commit `4ac94ec`.

- The engine and the program it serves take turns, but run on two cores that are each idle half of the time. The first patch lets them share one core, and separates them when the program computes or sleeps.
- The same patch only handles the signal that each stop raises while a FUSE file system is mounted. Until now it was always handled, because the app always passes `--fuse`.
- The second patch adds tests for the shared core, and the third documents it. `PROOT_NO_SHARED_CORE=1` switches the sharing off.

These are medians in ms of 7 alternating runs on a Pixel 11 Pro XL, in the adb shell and not in the app:

| Command | Before | After |
| --- | ---: | ---: |
| `find` | 2969 | 501 |
| `du` | 4977 | 704 |
| Create a `tar` | 3798 | 1178 |
| Extract a `tar` | 1537 | 472 |
| 3 Python starts | 1991 | 760 |
| Compile Python modules to bytecode | 1489 | 488 |
| 4 `find` at once | 3595 | 1242 |
| `git status` | 344 | 259 |
| 40 program starts in `sh` | 549 | 451 |
| Program starts in parallel | 633 | 609 |

Times vary a lot between runs, often by a factor of two or more. `droidnative/measurements.txt` has the ranges, and the other cases that were measured. Where most of the time is spent computing, or in many programs at once, the gain is small.

Outputs were the same with both engines, and so were the results of an older PRoot test suite: 110 pass, 6 fail, 4 give no result and 9 are skipped.

Not tested: the app itself, the display, 32-bit programs, and FUSE after the signal change.

The patches are under PRoot's licence, GPL version 2 or later, in `droidnative/COPYING`.

## Shroot

No patch. Version 1.2.0 (`c18a372`) already answers many calls inside the guest's own thread or over shared memory, spins briefly before it sleeps, and asks the kernel for same-core wake-ups. Keeping the guest on the supervisor's core, as `core_share` does, would work against that spinning. This comes from reading its code and documents, not from measuring it.
