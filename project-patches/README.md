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

## Shroot

No patch. Version 1.2.0 (`c18a372`) already answers many calls inside the guest's own thread or over shared memory, spins briefly before it sleeps, and asks the kernel for same-core wake-ups. Keeping the guest on the supervisor's core, as `core_share` does, would work against that spinning. This comes from reading its code and documents, not from measuring it.
