package io.github.maceip.guestruntime

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.IBinder
import android.os.Parcel
import android.os.ParcelFileDescriptor
import android.os.Process
import android.os.RemoteException
import java.io.File
import java.io.IOException
import java.util.concurrent.CompletableFuture
import java.util.concurrent.CountDownLatch
import java.util.concurrent.ExecutionException
import java.util.concurrent.Executor
import java.util.concurrent.TimeUnit
import java.util.concurrent.TimeoutException
import java.util.concurrent.atomic.AtomicBoolean

/**
 * A guest program that Android doesn't count as a child process.
 *
 * Since Android 12, only 32 child processes of all apps together may exist, and Android kills the
 * ones above that, starting with the oldest of the least important app. Users can only turn this
 * off in the developer options. Processes that Android itself started for an app don't count, so
 * this has Android start a service, and runs the program inside of that process.
 *
 * It takes longer to start and uses more memory than a child process, so it's for the few programs
 * that have to stay alive, such as a display server or a session manager. Programs that this one
 * starts are child processes and do count.
 */
public class GuestProcess private constructor(
    private val context: Context,
    private val slot: Class<out GuestService>,
    /** The process ID, which can be used to send signals. */
    public val pid: Int,
    private val connection: ServiceConnection,
    private val ended: CountDownLatch,
) {
    public val isAlive: Boolean get() = ended.count > 0

    /**
     * Waits until the program ends, and returns its exit status, or 128 plus the number of the
     * signal that ended it, like shells do. Returns null if Android didn't keep it.
     */
    public fun waitFor(): Int? {
        ended.await()
        val manager = context.getSystemService(ActivityManager::class.java)
        // Android notices the end before it knows the reason, which is unknown until then.
        repeat(20) {
            val info = manager.getHistoricalProcessExitReasons(context.packageName, pid, 1)
                .firstOrNull()
            if (info != null && info.reason != ApplicationExitInfo.REASON_UNKNOWN) {
                return when (info.reason) {
                    ApplicationExitInfo.REASON_EXIT_SELF -> info.status
                    ApplicationExitInfo.REASON_SIGNALED -> 128 + info.status
                    ApplicationExitInfo.REASON_CRASH_NATIVE -> 128 + info.status
                    else -> null
                }
            }
            Thread.sleep(100)
        }
        return null
    }

    /** Ends the program right away. */
    public fun destroy() {
        if (isAlive) Process.killProcess(pid)
    }

    public companion object {
        /** How many of these can run at the same time. */
        public val maxCount: Int get() = GuestService.slots.size

        private val used = mutableSetOf<Class<out GuestService>>()

        /**
         * Starts a program. The first part of the command is its path. It can also be the path of
         * its loader, which other C libraries than Android's need. The file descriptors stay open
         * in this process. Don't call this on the main thread.
         *
         * @throws IOException if all slots are in use or Android doesn't start the process
         */
        @Throws(IOException::class)
        public fun start(
            context: Context,
            command: List<String>,
            environment: Map<String, String>,
            directory: File,
            input: ParcelFileDescriptor,
            output: ParcelFileDescriptor,
            error: ParcelFileDescriptor,
        ): GuestProcess {
            require(command.isNotEmpty()) { "The command is empty" }
            val application = context.applicationContext
            val slot = synchronized(used) {
                GuestService.slots.firstOrNull { used.add(it) }
            } ?: throw IOException("All $maxCount slots for guest processes are in use")

            val service = CompletableFuture<IBinder>()
            val connection = object : ServiceConnection {
                override fun onServiceConnected(name: ComponentName, binder: IBinder) {
                    service.complete(binder)
                }

                override fun onServiceDisconnected(name: ComponentName) = Unit
            }
            val released = AtomicBoolean()
            val release = {
                if (released.compareAndSet(false, true)) {
                    // Otherwise Android would start the service again.
                    application.unbindService(connection)
                    synchronized(used) { used.remove(slot) }
                }
            }
            try {
                val bound = application.bindService(
                    Intent(application, slot),
                    Context.BIND_AUTO_CREATE or Context.BIND_IMPORTANT,
                    Executor { it.run() },
                    connection,
                )
                if (!bound) throw IOException("Android didn't start $slot")
                val binder = service.get(20, TimeUnit.SECONDS)
                val ended = CountDownLatch(1)
                binder.linkToDeath({
                    release()
                    ended.countDown()
                }, 0)
                val pid = binder.send(command, environment, directory, listOf(input, output, error))
                return GuestProcess(application, slot, pid, connection, ended)
            } catch (e: TimeoutException) {
                release()
                throw IOException("Android didn't start $slot in time", e)
            } catch (e: ExecutionException) {
                release()
                throw IOException(e)
            } catch (e: RemoteException) {
                release()
                throw IOException("The process ended before the program started", e)
            }
        }

        private fun IBinder.send(
            command: List<String>,
            environment: Map<String, String>,
            directory: File,
            descriptors: List<ParcelFileDescriptor>,
        ): Int {
            val data = Parcel.obtain()
            val reply = Parcel.obtain()
            try {
                for (strings in listOf(command, environment.map { (name, value) -> "$name=$value" })) {
                    data.writeInt(strings.size)
                    for (string in strings) data.writeByteArray(string.toByteArray())
                }
                data.writeByteArray(directory.path.toByteArray())
                for (descriptor in descriptors) descriptor.writeToParcel(data, 0)
                transact(GuestService.PREPARE, data, reply, 0)
                val pid = reply.readInt()
                Parcel.obtain().let { empty ->
                    transact(GuestService.START, empty, null, IBinder.FLAG_ONEWAY)
                    empty.recycle()
                }
                return pid
            } finally {
                data.recycle()
                reply.recycle()
            }
        }
    }
}
