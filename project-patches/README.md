# Changes for other projects

Speedups written for open source projects that run Linux or Windows programs on Android. They are patches to apply to a copy of each project. None of them has been sent to its authors.

## TAWC

Three patches for [`tawcroot`](https://github.com/wmww/tawc), made against commit `dbbb002`. The first checks each folder of a path once instead of on every call. The second skips needless work when a program starts. The third adds tests for the first.

```sh
git am /path/to/project-patches/tawc/*.patch
```

Medians in ms of 21 alternating runs on a Pixel 11 Pro XL, pinned to CPU 5, in the adb shell and not in an app. Only the first patch was applied:

| Command | No engine | Before | After |
| --- | ---: | ---: | ---: |
| `git status`, 2,000 files, one thread | 32.86 | 131.60 | 75.39 |
| `git status`, 2,000 files, default threads | 37.13 | 183.98 | 96.78 |
| `ls -lR` of the Python library | 10.89 | 32.32 | 26.94 |
| `tar` of the Python library to `/dev/null` | 11.77 | 86.50 | 80.28 |
| 50 program starts in `bash` | 113.01 | 227.47 | 227.89 |

Still to do: run TAWC's tests on a phone with these patches, and measure the second one.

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

Pixels matched the original in 4,000 random requests, but error handling was added to the queued uploads after that. The second patch hasn't run on a phone, so no speedup is claimed for it. BionicX's own runtime test and real desktop apps haven't been run with either.

The patches are under BionicX's licence, in `bionicx/LICENSE`.

## android-on-linux

Two patches for [android-on-linux](https://github.com/Meapri/android-on-linux), made against commit `bf2c883`. **They have never run on a phone, so there are no times for them yet.** The phone was disconnected before the first measurement.

They are meant to make every program start cheaper:

- The supervisor no longer stops each process and thread on its way out. Nothing used that stop.
- Programs no longer load `libdl.so.2`, which has been empty since glibc 2.34. There is a fallback for older versions.
- About 95 symbol lookups per start use one scan of the symbol tables, and fall back to `dlsym`.

On a Mac they build, `make check` passes, and `pytest` has the same 44 failures and 1 error with and without them.

The patches are under the project's MIT licence, in `android-on-linux/LICENSE`.

## DroidNative

Three patches for [DroidNative's engine](https://github.com/DroidNative/proot), its version of PRoot, made against commit `4ac94ec`. **They aren't proven yet, so no speedup is claimed.** The phone was disconnected during the measurements.

- The engine and the program it serves take turns, but run on two cores that are each idle half of the time. The first patch lets them share one core, and separates them when the program computes or sleeps.
- The same patch only handles the signal that each stop raises while a FUSE file system is mounted. Until now it was always handled, because the app always passes `--fuse`.
- The second patch adds tests for the shared core, and the third documents it. `PROOT_NO_SHARED_CORE=1` switches the sharing off.

The idea comes from the original engine, which was faster when the engine and its programs were all kept on CPU 5. These are medians in ms of 3 runs on a Pixel 11 Pro XL, in the adb shell and not in the app:

| Command, original engine | Any core | CPU 5 only |
| --- | ---: | ---: |
| 3 Python starts | 1243 | 438 |
| 40 program starts in `sh` | 407 | 207 |

The patched engine has run `find` and `du` once each. That says little, because times for the original engine varied up to tenfold between sessions: `du` took 329 to 706 ms in one and 4,908 ms in another.

Not tested: programs that run in parallel, programs that compute while others make calls, FUSE after the signal change, and the app itself. The new tests need a Linux computer and haven't been run.

The patches are under PRoot's licence, GPL version 2 or later, in `droidnative/COPYING`.

## Shroot

No patch. Version 1.2.0 (`c18a372`) already answers many calls inside the guest's own thread or over shared memory, spins briefly before it sleeps, and asks the kernel for same-core wake-ups. Keeping the guest on the supervisor's core, as `core_share` does, would work against that spinning. This comes from reading its code and documents, not from measuring it.
