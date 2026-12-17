package org.x64vm

/**
 * JNI facade over the native x64vm core (native/x64vm).
 *
 * All native methods are implemented in native/x64vm/jni/x64vm_jni.cpp.
 * One [X64Vm] instance == one QEMU process.
 */
class X64Vm private constructor() {

    /** RGBA frame delivery (M1 screendump path; M4 switches the producer). */
    interface FrameCallback {
        /** Called on a native thread — hop to the UI thread before touching views. */
        fun onFrame(rgba: ByteArray, width: Int, height: Int)
    }

    private var handle: Long = 0L

    val isRunning: Boolean
        get() = handle != 0L && status().contains("\"state\":\"running\"")

    /**
     * Create (but do not start) a VM session.
     *
     * @param qemuPath    executable qemu-system-x86_64 (bundled .so, chmod +x)
     * @param fwCodePath  edk2-x86_64-code.fd (read-only pflash)
     * @param fwVarsPath  writable NVRAM copy
     * @param workDir     app-private directory (QMP socket, logs, disk images)
     * @param ramMb       guest RAM, 512..6144
     * @param smp         vCPUs, 1..6
     * @param maxFps      frame capture rate (0 disables capture)
     */
    fun create(
        qemuPath: String,
        fwCodePath: String,
        fwVarsPath: String,
        workDir: String,
        qemuImgPath: String = "",
        diskPath: String = "",
        diskFormat: String = "qcow2",
        isoPath: String = "",
        bootFrom: String = "auto",
        ramMb: Int = 1024,
        smp: Int = 2,
        maxFps: Int = 4,
    ): Boolean {
        check(handle == 0L) { "VM already created" }
        handle = nativeCreate(
            qemuPath, fwCodePath, fwVarsPath, workDir,
            qemuImgPath, diskPath, diskFormat, isoPath, bootFrom,
            ramMb, smp, maxFps,
        )
        return handle != 0L
    }

    /** Create a thin QCOW2 disk image (Storage Engine). Standalone: no session needed. */
    fun createQcow2(qemuImgPath: String, path: String, sizeGb: Int): Boolean =
        nativeCreateQcow2(qemuImgPath, path, sizeGb)

    /** QKeyCode name ("a","ret","up","shift_l",…) */
    fun sendKey(qcode: String, down: Boolean): Boolean =
        handle != 0L && nativeSendKey(handle, qcode, down)

    fun sendMouseRel(dx: Int, dy: Int): Boolean =
        handle != 0L && nativeSendMouseRel(handle, dx, dy)

    fun sendMouseButton(button: Int, down: Boolean): Boolean =
        handle != 0L && nativeSendMouseButton(handle, button, down)

    /** JSON array of attached block devices: [{device,drv,file},…] */
    fun blockStatus(): String =
        if (handle != 0L) nativeBlockStatus(handle) else "[]"

    fun setFrameCallback(cb: FrameCallback?) {
        check(handle != 0L) { "VM not created" }
        nativeSetFrameCallback(handle, cb)
    }

    fun setFrameRate(fps: Int) {
        check(handle != 0L) { "VM not created" }
        nativeSetFrameRate(handle, fps)
    }

    fun start(): Boolean = guard { nativeStart(handle) }
    fun pause(): Boolean = guard { nativePause(handle) }
    fun resume(): Boolean = guard { nativeResume(handle) }
    fun stop(): Boolean = guard { nativeStop(handle) }

    /** JSON: {state,pid,thermalLevel,thermalPaused,error} */
    fun status(): String =
        if (handle != 0L) nativeStatus(handle) else "{\"state\":\"none\"}"

    /** Tail of the firmware debugcon log (UEFI boot progress). */
    fun firmwareLog(): String =
        if (handle != 0L) nativeFirmwareLog(handle) else ""

    /** Feed Android thermal status (PowerManager.THERMAL_STATUS_*). */
    fun setThermalLevel(level: Int) {
        if (handle != 0L) nativeSetThermalLevel(handle, level)
    }

    /** Destroy the session (stops the VM if running). */
    fun destroy() {
        if (handle != 0L) {
            nativeDestroy(handle)
            handle = 0L
        }
    }

    private inline fun guard(block: () -> Boolean): Boolean =
        handle != 0L && block()

    private external fun nativeCreate(
        qemuPath: String, fwCodePath: String, fwVarsPath: String,
        workDir: String, qemuImgPath: String, diskPath: String,
        diskFormat: String, isoPath: String, bootFrom: String,
        ramMb: Int, smp: Int, maxFps: Int,
    ): Long

    private external fun nativeCreateQcow2(qemuImgPath: String, path: String, sizeGb: Int): Boolean
    private external fun nativeSendKey(handle: Long, qcode: String, down: Boolean): Boolean
    private external fun nativeSendMouseRel(handle: Long, dx: Int, dy: Int): Boolean
    private external fun nativeSendMouseButton(handle: Long, button: Int, down: Boolean): Boolean
    private external fun nativeBlockStatus(handle: Long): String

    private external fun nativeDestroy(handle: Long)
    private external fun nativeStart(handle: Long): Boolean
    private external fun nativePause(handle: Long): Boolean
    private external fun nativeResume(handle: Long): Boolean
    private external fun nativeStop(handle: Long): Boolean
    private external fun nativeStatus(handle: Long): String
    private external fun nativeFirmwareLog(handle: Long): String
    private external fun nativeSetThermalLevel(handle: Long, level: Int)
    private external fun nativeSetFrameRate(handle: Long, fps: Int)
    private external fun nativeSetFrameCallback(handle: Long, cb: FrameCallback?)

    companion object {
        init {
            System.loadLibrary("x64vm")
        }
    }
}
