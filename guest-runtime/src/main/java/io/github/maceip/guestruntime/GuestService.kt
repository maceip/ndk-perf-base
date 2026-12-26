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
        override fun onTransact(code: Int, data: Parcel, reply: Parcel?, flags: Int): Boolean {
            if (code != START) return super.onTransact(code, data, reply, flags)
            val command = data.readStrings()
            val environment = data.readStrings()
            val directory = data.createByteArray()!!
            val (input, output, error) = List(3) {
                ParcelFileDescriptor.CREATOR.createFromParcel(data).detachFd()
            }
            reply!!.writeInt(Process.myPid())
            // This has to be the main thread, which doesn't come back.
            Handler(Looper.getMainLooper()).post {
                System.loadLibrary("guest_runtime")
                runInProcess(command, environment, directory, input, output, error)
                exitProcess(CANNOT_START)
            }
            return true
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
        const val START = IBinder.FIRST_CALL_TRANSACTION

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
