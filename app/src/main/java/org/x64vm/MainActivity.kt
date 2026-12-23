package org.x64vm

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.os.StatFs
import android.util.Log
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import java.io.File
import java.io.FileOutputStream

/**
 * M2 main screen:
 *  - ISO selection via Storage Access Framework (copied into app storage)
 *  - thin QCOW2 disk creation (bundled qemu-img)
 *  - VM lifecycle + firmware log + block-device status
 *  - input forwarding: hardware keyboard → QMP qcodes, touch → relative mouse
 */
class MainActivity : Activity(), SurfaceHolder.Callback {

    private lateinit var vm: X64Vm
    private var sessionReady = false
    private var running = false

    private lateinit var statusView: TextView
    private lateinit var logView: TextView
    private lateinit var screen: SurfaceView
    private lateinit var startBtn: Button
    private lateinit var pauseBtn: Button
    private lateinit var stopBtn: Button
    private lateinit var isoBtn: Button
    private lateinit var diskBtn: Button

    // persistent [app] lines + last firmware tail: logView is re-rendered from
    // both so the 1 Hz firmware refresh can no longer wipe app diagnostics.
    private val appLines = ArrayDeque<String>()
    private var fwTail = ""

    private val ui = Handler(Looper.getMainLooper())
    private var lastBitmap: Bitmap? = null
    private var thermalManager: PowerManager? = null

    // M2 config state
    private var isoPath: String? = null          // app-private copy of picked ISO
    private var diskSizeGb = 64                  // cycle: 32 → 64 → 128
    private val diskPath: String get() = File(filesDir, "vm/disk.qcow2").absolutePath
    private val qemuImgPath: String
        get() = File(applicationInfo.nativeLibraryDir, "libqemu-img.so").absolutePath

    private val thermalListener = object : PowerManager.OnThermalStatusChangedListener {
        override fun onThermalStatusChanged(status: Int) {
            Log.i(TAG, "thermal status -> $status")
            if (sessionReady) vm.setThermalLevel(status)
            if (status >= PowerManager.THERMAL_STATUS_SEVERE) {
                ui.post { appendLog("[thermal] level $status — guest throttling engaged") }
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.rgb(18, 18, 24))
            setPadding(24, 24, 24, 24)
        }

        statusView = TextView(this).apply {
            setTextColor(Color.rgb(120, 220, 160)); text = "state: none"; textSize = 14f
        }
        screen = SurfaceView(this)
        logView = TextView(this).apply {
            setTextColor(Color.rgb(170, 170, 190)); textSize = 11f
            text = "firmware log:\n"
        }

        startBtn = Button(this).apply { text = "Start"; isEnabled = false }
        pauseBtn = Button(this).apply { text = "Pause"; isEnabled = false }
        stopBtn  = Button(this).apply { text = "Stop";  isEnabled = false }
        isoBtn   = Button(this).apply { text = "ISO: none" }
        diskBtn  = Button(this).apply { text = "Disk: 64 GB" }

        val buttons = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            addView(startBtn, lp()); addView(pauseBtn, lp()); addView(stopBtn, lp())
        }
        val media = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            addView(isoBtn, lp()); addView(diskBtn, lp())
        }

        root.addView(statusView)
        root.addView(screen, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        root.addView(media)
        root.addView(buttons)
        root.addView(logView, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        setContentView(root)

        screen.holder.addCallback(this)
        installInputForwarding()
        appendLog("[app] build C (2026-12-23) — auto-key v3")

        startBtn.setOnClickListener { startVm() }
        pauseBtn.setOnClickListener { togglePause() }
        stopBtn.setOnClickListener { stopVm() }
        isoBtn.setOnClickListener { pickIso() }
        diskBtn.setOnClickListener { cycleDiskSize() }

        rebuildSession()
        pollStatus()
    }

    private fun lp() = LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f)

    // ---------------------------------------------------------------- session

    /** (Re)create the native VM session from current ISO/disk settings. */
    private fun rebuildSession() {
        try {
            if (sessionReady) { vm.destroy(); sessionReady = false }
            val nativeDir = applicationInfo.nativeLibraryDir
            val qemu = File(nativeDir, "libqemu-system-x86_64.so")
            if (!qemu.exists()) {
                statusView.text = "error: bundled qemu missing at ${qemu.absolutePath}"
                return
            }
            val chmodOk = qemu.setExecutable(true, false)
            if (!qemu.canExecute()) {
                statusView.text =
                    "error: qemu not executable (chmod ok=$chmodOk): ${qemu.absolutePath}"
                return
            }
            File(qemuImgPath).setExecutable(true, false)

            val fwDir = File(filesDir, "firmware").apply { mkdirs() }
            val fwCode = File(fwDir, "edk2-x86_64-code.fd")
            val fwVars = File(fwDir, "edk2-i386-vars.fd")
            for (name in listOf(
                "edk2-x86_64-code.fd", "edk2-i386-vars.fd",
                "vgabios-stdvga.bin", "kvmvapic.bin",
            )) {
                val f = File(fwDir, name)
                if (!f.exists()) assets.open("firmware/$name")
                    .use { inp -> f.outputStream().use { inp.copyTo(it) } }
            }

            val work = File(filesDir, "vm").apply { mkdirs() }

            vm = X64Vm()
            val ok = vm.create(
                qemuPath = qemu.absolutePath,
                fwCodePath = fwCode.absolutePath,
                fwVarsPath = fwVars.absolutePath,
                workDir = work.absolutePath,
                qemuImgPath = qemuImgPath,
                diskPath = diskPath,
                diskFormat = "qcow2",
                isoPath = isoPath ?: "",
                bootFrom = "auto",          // ISO attached → cdrom-first (installer)
                ramMb = 1024,
                smp = 2,
                maxFps = 4,
            )
            if (!ok) { statusView.text = "error: nativeCreate failed"; return }
            vm.setFrameCallback(object : X64Vm.FrameCallback {
                override fun onFrame(rgba: ByteArray, width: Int, height: Int) {
                    val bmp = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
                    bmp.copyPixelsFromBuffer(java.nio.ByteBuffer.wrap(rgba))
                    ui.post { drawFrame(bmp) }
                }
            })
            sessionReady = true
            startBtn.isEnabled = true
            isoBtn.isEnabled = true
            diskBtn.isEnabled = true
        } catch (t: Throwable) {
            statusView.text = "init failed: ${t.message}"
            Log.e(TAG, "rebuildSession", t)
        }
    }

    // ---------------------------------------------------------------- media

    private fun pickIso() {
        if (running) { toast("Stop the VM before changing the ISO"); return }
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
            putExtra(Intent.EXTRA_MIME_TYPES, arrayOf(
                "application/x-iso9660-image", "application/octet-stream", "*/*"))
        }
        startActivityForResult(intent, REQ_PICK_ISO)
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != REQ_PICK_ISO || resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        val name = uri.lastPathSegment?.substringAfterLast('/') ?: "install.iso"
        val dest = File(filesDir, "isos/${name.replace(Regex("[^A-Za-z0-9._-]"), "_")}")
        Thread {
            try {
                // free-space guard: need ISO size + disk headroom
                val needed = contentResolver.openInputStream(uri)?.use { it.available().toLong() }
                    ?: 0L
                val free = StatFs(filesDir.path).availableBytes
                if (needed * 2 > free) {
                    ui.post { toast("Not enough storage for ISO copy") }
                    return@Thread
                }
                dest.parentFile?.mkdirs()
                val total = contentResolver.openInputStream(uri)?.use { input ->
                    FileOutputStream(dest).use { out -> input.copyTo(out) }
                } ?: throw IllegalStateException("cannot open $uri")
                ui.post {
                    isoPath = dest.absolutePath
                    isoBtn.text = "ISO: ${dest.name.takeLast(24)}"
                    appendLog("[app] ISO ready: ${dest.name} (${total / (1024 * 1024)} MB)")
                    rebuildSession()
                }
            } catch (t: Throwable) {
                Log.e(TAG, "iso copy", t)
                ui.post { toast("ISO copy failed: ${t.message}") }
            }
        }.start()
    }

    private fun cycleDiskSize() {
        if (running) { toast("Stop the VM before changing disk size"); return }
        diskSizeGb = when (diskSizeGb) { 32 -> 64; 64 -> 128; else -> 32 }
        diskBtn.text = "Disk: $diskSizeGb GB"
        // size only applies to NEW images
        if (File(diskPath).exists()) {
            toast("Size applies to newly created disks (existing image kept)")
        }
    }

    // ---------------------------------------------------------------- VM ops

    private fun startVm() {
        Thread {
            try {
                val disk = File(diskPath)
                if (!disk.exists()) {
                    ui.post { appendLog("[app] creating ${diskSizeGb} GB QCOW2…") }
                    val ok = vm.createQcow2(qemuImgPath, diskPath, diskSizeGb)
                    if (!ok) {
                        ui.post { toast("qemu-img create failed"); startBtn.isEnabled = true }
                        return@Thread
                    }
                    ui.post { appendLog("[app] disk image ready: $diskPath") }
                }
                val started = vm.start()
                ui.post {
                    appendLog(if (started) "[app] VM started" else "[app] start FAILED: ${vm.status()}")
                    running = started
                    // Keep the screen on while the VM runs: screen-off raises the
                    // app's oom adj and MIUI/lmkd then kills the big qemu child.
                    if (started) window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                    if (started) startBootKeyInjector()
                    startBtn.isEnabled = !started
                    pauseBtn.isEnabled = started
                    stopBtn.isEnabled = started
                    isoBtn.isEnabled = !started
                    diskBtn.isEnabled = !started
                    pauseBtn.text = "Pause"
                }
            } catch (t: Throwable) {
                ui.post { toast("start failed: ${t.message}"); startBtn.isEnabled = true }
            }
        }.start()
    }

    private fun togglePause() {
        val st = vm.status()
        if (st.contains("\"state\":\"running\"")) {
            if (vm.pause()) pauseBtn.text = "Resume"
        } else if (st.contains("\"state\":\"paused\"")) {
            if (vm.resume()) pauseBtn.text = "Pause"
        }
    }

    // The Windows ISO's cdboot.efi prints "Press any key to boot from CD" and
    // returns EFI_TIMEOUT when no key can be pressed (there is no on-screen
    // keyboard yet), which dropped the guest into the UEFI shell. Tap SPACE
    // every second until the Windows loader chain appears (bootmgr/winload),
    // the shell is reached, 3 minutes pass, or the VM stops. The first tap and
    // any failure are logged on screen so a screenshot proves the injector ran.
    @Volatile private var bootKeysOn = false
    @Volatile private var bootKeysSeq = 0
    private fun startBootKeyInjector() {
        if (bootKeysOn) return
        bootKeysOn = true
        val seq = ++bootKeysSeq
        Thread {
            val t0 = System.currentTimeMillis()
            var taps = 0
            var reason: String? = null
            while (bootKeysOn && running) {
                val fw = try { vm.firmwareLog() } catch (e: Exception) { "" }
                if (fw.contains("bootmgr") || fw.contains("winload")) {
                    reason = "Windows loader seen"; break
                }
                if (fw.contains("Internal Shell")) {
                    reason = "UEFI shell reached"; break
                }
                if (System.currentTimeMillis() - t0 > 180_000) {
                    reason = "180s limit"; break
                }
                val ok = try {
                    val d = vm.sendKey("spc", true)
                    Thread.sleep(40)
                    val u = vm.sendKey("spc", false)
                    d && u
                } catch (e: Exception) { false }
                taps++
                if (taps <= 5 || taps % 10 == 0 || !ok) {
                    val m = if (ok) "[app] boot-key: SPACE tap #$taps"
                            else "[app] boot-key: sendKey FAILED (#$taps)"
                    ui.post { appendLog(m) }
                }
                Thread.sleep(1000)
            }
            if (reason != null) {
                val m = "[app] boot-key: stop — $reason after $taps taps"
                ui.post { appendLog(m) }
            }
            if (bootKeysSeq == seq) bootKeysOn = false
        }.start()
    }

    private fun stopVm() {
        vm.stop()
        bootKeysOn = false
        window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        appendLog("[app] VM stopped")
        running = false
        startBtn.isEnabled = true
        pauseBtn.isEnabled = false
        stopBtn.isEnabled = false
        isoBtn.isEnabled = true
        diskBtn.isEnabled = true
        pauseBtn.text = "Pause"
    }

    // ---------------------------------------------------------------- input

    private fun installInputForwarding() {
        // Hardware keyboard → QMP qcodes
        screen.isFocusable = true
        screen.isFocusableInTouchMode = true
        screen.requestFocus()
        screen.setOnKeyListener { _, keyCode, event ->
            val q = androidKeyToQcode(keyCode) ?: return@setOnKeyListener false
            when (event.action) {
                KeyEvent.ACTION_DOWN -> { if (event.repeatCount == 0) vm.sendKey(q, true); true }
                KeyEvent.ACTION_UP -> { vm.sendKey(q, false); true }
                else -> false
            }
        }

        // Touch → relative mouse motion + left button
        var lastX = 0f; var lastY = 0f
        screen.setOnTouchListener { _: View, e: MotionEvent ->
            if (!running) return@setOnTouchListener false
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    lastX = e.x; lastY = e.y
                    vm.sendMouseButton(0, true); true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (e.x - lastX).toInt(); val dy = (e.y - lastY).toInt()
                    lastX = e.x; lastY = e.y
                    if (dx != 0 || dy != 0) vm.sendMouseRel(dx * 2, dy * 2)
                    true
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    vm.sendMouseButton(0, false); true
                }
                else -> false
            }
        }
    }

    /** Android keycode → QEMU QKeyCode name (common set; M2 subset). */
    private fun androidKeyToQcode(code: Int): String? = when (code) {
        in KeyEvent.KEYCODE_A..KeyEvent.KEYCODE_Z -> ('a' + (code - KeyEvent.KEYCODE_A)).toString()
        in KeyEvent.KEYCODE_0..KeyEvent.KEYCODE_9 -> ('0' + (code - KeyEvent.KEYCODE_0)).toString()
        KeyEvent.KEYCODE_ENTER -> "ret"
        KeyEvent.KEYCODE_NUMPAD_ENTER -> "ret"
        KeyEvent.KEYCODE_ESCAPE -> "esc"
        KeyEvent.KEYCODE_TAB -> "tab"
        KeyEvent.KEYCODE_SPACE -> "spc"
        KeyEvent.KEYCODE_DEL -> "backspace"
        KeyEvent.KEYCODE_FORWARD_DEL -> "delete"
        KeyEvent.KEYCODE_MOVE_HOME -> "home"
        KeyEvent.KEYCODE_MOVE_END -> "end"
        KeyEvent.KEYCODE_PAGE_UP -> "pgup"
        KeyEvent.KEYCODE_PAGE_DOWN -> "pgdn"
        KeyEvent.KEYCODE_DPAD_UP -> "up"
        KeyEvent.KEYCODE_DPAD_DOWN -> "down"
        KeyEvent.KEYCODE_DPAD_LEFT -> "left"
        KeyEvent.KEYCODE_DPAD_RIGHT -> "right"
        KeyEvent.KEYCODE_SHIFT_LEFT -> "shift_l"
        KeyEvent.KEYCODE_SHIFT_RIGHT -> "shift_r"
        KeyEvent.KEYCODE_CTRL_LEFT -> "ctrl_l"
        KeyEvent.KEYCODE_CTRL_RIGHT -> "ctrl_r"
        KeyEvent.KEYCODE_ALT_LEFT -> "alt_l"
        KeyEvent.KEYCODE_ALT_RIGHT -> "alt_r"
        KeyEvent.KEYCODE_INSERT -> "insert"
        KeyEvent.KEYCODE_F1 -> "f1"; KeyEvent.KEYCODE_F2 -> "f2"
        KeyEvent.KEYCODE_F3 -> "f3"; KeyEvent.KEYCODE_F4 -> "f4"
        KeyEvent.KEYCODE_F5 -> "f5"; KeyEvent.KEYCODE_F6 -> "f6"
        KeyEvent.KEYCODE_F7 -> "f7"; KeyEvent.KEYCODE_F8 -> "f8"
        KeyEvent.KEYCODE_F9 -> "f9"; KeyEvent.KEYCODE_F10 -> "f10"
        KeyEvent.KEYCODE_F11 -> "f11"; KeyEvent.KEYCODE_F12 -> "f12"
        KeyEvent.KEYCODE_COMMA -> "comma"
        KeyEvent.KEYCODE_PERIOD -> "dot"
        KeyEvent.KEYCODE_SLASH -> "slash"
        KeyEvent.KEYCODE_BACKSLASH -> "backslash"
        KeyEvent.KEYCODE_SEMICOLON -> "semicolon"
        KeyEvent.KEYCODE_APOSTROPHE -> "apostrophe"
        KeyEvent.KEYCODE_GRAVE -> "grave"
        KeyEvent.KEYCODE_MINUS -> "minus"
        KeyEvent.KEYCODE_EQUALS -> "equal"
        KeyEvent.KEYCODE_LEFT_BRACKET -> "bracket_left"
        KeyEvent.KEYCODE_RIGHT_BRACKET -> "bracket_right"
        else -> null
    }

    // ---------------------------------------------------------------- display

    private fun drawFrame(bmp: Bitmap) {
        lastBitmap?.recycle()
        lastBitmap = bmp
        val holder = screen.holder
        if (!holder.surface.isValid) return
        val canvas: Canvas = holder.lockCanvas() ?: return
        try {
            canvas.drawColor(Color.BLACK)
            canvas.drawBitmap(bmp, null, Rect(0, 0, canvas.width, canvas.height),
                Paint(Paint.FILTER_BITMAP_FLAG))
        } finally {
            holder.unlockCanvasAndPost(canvas)
        }
    }

    private fun pollStatus() {
        ui.postDelayed(object : Runnable {
            override fun run() {
                if (sessionReady) {
                    val st = vm.status()
                    val blocks = vm.blockStatus()
                    val diskNote = if (blocks.contains("disk.qcow2")) " · disk✓" else ""
                    statusView.text = "state: $st$diskNote"
                    val tail = vm.firmwareLog()
                    if (tail.isNotEmpty()) {
                        fwTail = tail.takeLast(1500)
                        renderLog()
                    }
                }
                ui.postDelayed(this, 1000)
            }
        }, 1000)
    }

    private fun attachThermal() {
        val pm = getSystemService(Context.POWER_SERVICE) as PowerManager
        thermalManager = pm
        try { pm.addThermalStatusListener(thermalListener) }
        catch (t: Throwable) { Log.w(TAG, "thermal listener unavailable", t) }
    }

    private fun appendLog(line: String) {
        appLines.addLast(line)
        while (appLines.size > 15) appLines.removeFirst()
        renderLog()
    }

    // Render app diagnostics ABOVE the firmware tail. Before this, appendLog
    // wrote into logView and pollStatus overwrote the whole view every second,
    // so every "[app]" line (VM started, boot-key taps, failures) vanished
    // within 1 s and was never visible in a screenshot.
    private fun renderLog() {
        logView.text = appLines.joinToString("\n") + "\n\nfirmware log:\n" + fwTail
    }
    private fun toast(msg: String) = Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()

    override fun surfaceCreated(holder: SurfaceHolder) {}
    override fun surfaceChanged(holder: SurfaceHolder, format: Int, w: Int, h: Int) {}
    override fun surfaceDestroyed(holder: SurfaceHolder) {
        lastBitmap?.recycle(); lastBitmap = null
    }

    override fun onResume() { super.onResume(); attachThermal() }

    override fun onDestroy() {
        ui.removeCallbacksAndMessages(null)
        try { thermalManager?.removeThermalStatusListener(thermalListener) } catch (_: Throwable) {}
        if (sessionReady) vm.destroy()
        super.onDestroy()
    }

    companion object {
        private const val TAG = "X64VM"
        private const val REQ_PICK_ISO = 41
    }
}
