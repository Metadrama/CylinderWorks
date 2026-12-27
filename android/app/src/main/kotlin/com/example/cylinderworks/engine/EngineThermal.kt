package com.example.cylinderworks.engine

import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner

/** Device signals only. Lifecycle, SurfaceView and PowerManager callbacks all run on main. */
internal class EngineThermal(
    context: Context,
    private val lifecycle: Lifecycle,
    private var handle: Long,
) : DefaultLifecycleObserver, Runnable {
    companion object {
        // Android can return NaN if queried more than once in ten seconds. Share
        // the last sample across rapid pauses and platform-view recreation.
        private const val SAMPLE_MS = 12_000L
        private var nextSampleMs = 0L
        private var headroom = -1f
    }

    private val power = context.applicationContext.getSystemService(PowerManager::class.java)
    private val handler = Handler(Looper.getMainLooper())
    private var listener: PowerManager.OnThermalStatusChangedListener? = null
    private var surfaceReady = false
    private var status = -1

    init {
        lifecycle.addObserver(this)
    }

    override fun onResume(owner: LifecycleOwner) = start()
    override fun onPause(owner: LifecycleOwner) = stop()
    override fun onDestroy(owner: LifecycleOwner) = dispose()

    fun dispose() {
        lifecycle.removeObserver(this)
        stop()
        handle = 0L
    }

    fun setSurfaceReady(ready: Boolean) {
        surfaceReady = ready
        if (ready && lifecycle.currentState == Lifecycle.State.RESUMED) start() else stop()
    }

    private fun start() {
        if (!surfaceReady || handle == 0L || listener != null) return
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q || power == null) {
            NativeBridge.nativeSetThermal(handle, -1, -1f)
            return
        }
        val current = object : PowerManager.OnThermalStatusChangedListener {
            override fun onThermalStatusChanged(newStatus: Int) {
                // A callback posted before removal may arrive after a new resume.
                if (listener !== this) return
                status = newStatus
                NativeBridge.nativeSetThermal(handle, status, headroom)
            }
        }
        listener = current
        try {
            power.addThermalStatusListener(current)
        } catch (_: RuntimeException) {
            // Some devices provide only a single reading or only headroom.
        }
        status = try { power.currentThermalStatus } catch (_: RuntimeException) { -1 }
        run()
    }

    override fun run() {
        if (listener == null || power == null) return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val now = SystemClock.elapsedRealtime()
            if (now >= nextSampleMs) {
                headroom = try {
                    // 0 requests the current reading; values above 1 are meaningful.
                    power.getThermalHeadroom(0).takeIf { it.isFinite() && it >= 0f } ?: -1f
                } catch (_: RuntimeException) {
                    -1f
                }
                nextSampleMs = now + SAMPLE_MS
            }
            handler.postDelayed(this, nextSampleMs - now)
        }
        NativeBridge.nativeSetThermal(handle, status, headroom)
    }

    private fun stop() {
        val old = listener ?: return
        listener = null
        handler.removeCallbacks(this)
        try {
            power?.removeThermalStatusListener(old)
        } catch (_: RuntimeException) {
            // Registration or the thermal service itself may have failed.
        }
        NativeBridge.nativeSetThermal(handle, -1, -1f)
    }
}
