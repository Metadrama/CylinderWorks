package com.example.cylinderworks.engine

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner

/** Main-thread owner of one view's focus request, independent of Flutter polling. */
internal class EngineAudioFocus(
    context: Context,
    private val lifecycle: Lifecycle,
    private var handle: Long
) : DefaultLifecycleObserver, Runnable {
    private val app = context.applicationContext
    private val manager = app.getSystemService(AudioManager::class.java)
    private val handler = Handler(Looper.getMainLooper())
    private val preferences = app.getSharedPreferences("engine", Context.MODE_PRIVATE)
    private var request: AudioFocusRequest? = null
    private var resumed = false
    private var surfaceReady = false
    private var draining = false
    private var blocked = false
    val interrupted: Boolean get() = blocked && wanted()

    // AAudio handles stream disconnections. Don't automatically switch from
    // headphones to the loudspeaker when Android warns that a route is noisy.
    private val noisy = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == AudioManager.ACTION_AUDIO_BECOMING_NOISY) release(blockReplay = true)
        }
    }

    init {
        NativeBridge.nativeSetAudioEnabled(handle, preferences.getBoolean("audioEnabled", true))
        lifecycle.addObserver(this)
    }

    override fun onResume(owner: LifecycleOwner) {
        resumed = true
        refresh()
    }

    override fun onPause(owner: LifecycleOwner) {
        resumed = false
        release()
    }

    override fun onDestroy(owner: LifecycleOwner) = dispose()

    fun dispose() {
        resumed = false
        lifecycle.removeObserver(this)
        release()
        handle = 0L
    }

    fun setSurfaceReady(ready: Boolean) {
        if (surfaceReady == ready) return
        surfaceReady = ready
        refresh()
    }

    fun setEnabled(enabled: Boolean) {
        NativeBridge.nativeSetAudioEnabled(handle, enabled)
        preferences.edit().putBoolean("audioEnabled", enabled).apply()
        refresh(userPlay = enabled)
    }

    private fun wanted() = handle != 0L && resumed && surfaceReady && NativeBridge.nativeWantsAudio(handle)

    fun refresh(allowRequest: Boolean = true, userPlay: Boolean = false) {
        if (userPlay) {
            blocked = false
            // A user can press Retry before the idle check has observed a
            // failed backend. End that request before trying another one.
            if (request != null && !wanted()) release()
        }
        if (!wanted()) {
            release()
            return
        }
        draining = false
        if (!allowRequest || blocked || request != null) return
        if (manager == null) {
            blocked = true
            return
        }
        val attributes = AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_GAME)
            .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
            .build()
        lateinit var next: AudioFocusRequest
        next = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(attributes)
            .setWillPauseWhenDucked(true)
            .setOnAudioFocusChangeListener({ change ->
                // Ignore callbacks already queued for an abandoned request.
                if (request === next) {
                    when (change) {
                        AudioManager.AUDIOFOCUS_GAIN -> {
                            if (wanted()) NativeBridge.nativeSetAudioFocused(handle, true) else release()
                        }
                        AudioManager.AUDIOFOCUS_LOSS -> release(blockReplay = true)
                        else -> NativeBridge.nativeSetAudioFocused(handle, false)
                    }
                }
            }, handler)
            .build()
        if (manager.requestAudioFocus(next) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            blocked = true
            return
        }
        request = next
        val filter = IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY)
        if (Build.VERSION.SDK_INT >= 33) {
            app.registerReceiver(noisy, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            app.registerReceiver(noisy, filter)
        }
        NativeBridge.nativeSetAudioFocused(handle, true)
        handler.postDelayed(this, 125)
    }

    override fun run() {
        if (request == null) return
        // A failed start can still be spinning. Once motion actually stops,
        // give the last buffered ticks one interval to reach the speaker.
        val idle = !wanted()
        if (idle && draining) {
            release()
            return
        }
        draining = idle
        handler.postDelayed(this, 125)
    }

    private fun release(blockReplay: Boolean = false) {
        val previous = request ?: return
        if (blockReplay) blocked = true
        request = null
        handler.removeCallbacks(this)
        NativeBridge.nativeSetAudioFocused(handle, false)
        app.unregisterReceiver(noisy)
        manager?.abandonAudioFocusRequest(previous)
    }
}
