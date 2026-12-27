package io.github.maceip.guestruntime

import android.app.Service
import android.content.Intent
import android.os.Binder
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.Parcel
import android.os.ParcelFileDescriptor
import android.os.Process
import kotlin.system.exitProcess

/**
 * A process that Android starts, and that then turns into a guest program. Each one needs a class
 * and an entry in the manifest.
 */
internal abstract class GuestService : Service() {
    private val binder = object : Binder() {
        private lateinit var program: Runnable

        override fun onTransact(code: Int, data: Parcel, reply: Parcel?, flags: Int): Boolean {
            when (code) {
                PREPARE -> prepare(data, reply!!)
                // This has to be the main thread, which doesn't come back.
                START -> Handler(Looper.getMainLooper()).post(program)
                else -> return super.onTransact(code, data, reply, flags)
            }
            return true
        }

        private fun prepare(data: Parcel, reply: Parcel) {
            val command = data.readStrings()
            val environment = data.readStrings()
            val directory = data.createByteArray()!!
            val (input, output, error) = List(3) {
                ParcelFileDescriptor.CREATOR.createFromParcel(data).detachFd()
            }
            program = Runnable {
                System.loadLibrary("guest_runtime")
                runInProcess(command, environment, directory, input, output, error)
                exitProcess(CANNOT_START)
            }
            reply.writeInt(Process.myPid())
        }
    }

    override fun onBind(intent: Intent): IBinder = binder

    internal class Slot0 : GuestService()
    internal class Slot1 : GuestService()
    internal class Slot2 : GuestService()
    internal class Slot3 : GuestService()
    internal class Slot4 : GuestService()
    internal class Slot5 : GuestService()
    internal class Slot6 : GuestService()
    internal class Slot7 : GuestService()

    internal companion object {
        /** Takes the program, and returns the process ID. */
        const val PREPARE = IBinder.FIRST_CALL_TRANSACTION

        /**
         * Starts it, which stops all of the app's threads. So this has no reply, and the one for
         * [PREPARE] has to have arrived.
         */
        const val START = IBinder.FIRST_CALL_TRANSACTION + 1

        /** What shells return if a program can't be started. */
        const val CANNOT_START = 127

        val slots = listOf(
            Slot0::class.java,
            Slot1::class.java,
            Slot2::class.java,
            Slot3::class.java,
            Slot4::class.java,
            Slot5::class.java,
            Slot6::class.java,
            Slot7::class.java,
        )

        @JvmStatic
        private external fun runInProcess(
            command: Array<ByteArray>,
            environment: Array<ByteArray>,
            directory: ByteArray,
            input: Int,
            output: Int,
            error: Int,
        )

        private fun Parcel.readStrings() = Array(readInt()) { createByteArray()!! }
    }
}
