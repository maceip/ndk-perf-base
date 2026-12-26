package io.github.maceip.nativechecks

import org.gradle.api.Action
import org.gradle.api.provider.ListProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.Nested

/** Configures the checks that `checkNative` does besides the one for 16 KB pages. */
public abstract class NativeChecksExtension {
    /**
     * Whether to look for mistakes in how the app uses Vulkan while its device tests run. This
     * downloads the Khronos validation layer. It needs Android 11 or newer on the device.
     */
    public abstract val vulkanValidation: Property<Boolean>

    @get:Nested
    public abstract val benchmarks: BenchmarkOptions

    public fun benchmarks(configure: Action<BenchmarkOptions>): Unit = configure.execute(benchmarks)
}

/** Which benchmarks to compare with the code that this branch started from. */
public abstract class BenchmarkOptions {
    /** The CMake target of an executable that uses Google Benchmark. Without it, nothing is compared. */
    public abstract val target: Property<String>

    /** Extra CMake arguments for building [target], such as an option that turns it on. */
    public abstract val cmakeArguments: ListProperty<String>

    /** Arguments for Google Benchmark, such as `--benchmark_filter`. */
    public abstract val arguments: ListProperty<String>

    public abstract val abi: Property<String>

    /**
     * The branch to compare with, `main` by default. What's compared is the last commit that this
     * branch has in common with it. `-PnativeChecks.baseline` overrides this.
     */
    public abstract val baseline: Property<String>

    /** How much slower a benchmark can get before the check fails. */
    public abstract val maxSlowdownPercent: Property<Int>

    /** Whether to stay on the fastest core. Turn this off for benchmarks that use several threads. */
    public abstract val singleCore: Property<Boolean>
}
