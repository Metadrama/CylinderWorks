package com.example.cylinderworks

import android.app.Activity
import android.content.Context
import android.hardware.input.InputManager
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import com.example.cylinderworks.engine.EngineControlRegistry
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodChannel

/** Main-thread bridge. A generation fences off commands still queued at disconnect. */
internal class GamepadInput(private val activity: Activity, messenger: BinaryMessenger) :
    InputManager.InputDeviceListener {
    private val channel = MethodChannel(messenger, "engine/gamepad")
    private val prefs = activity.getSharedPreferences("gamepad", Context.MODE_PRIVATE)
    private val manager = activity.getSystemService(Context.INPUT_SERVICE) as InputManager
    private val handler = Handler(Looper.getMainLooper())
    private var generation = 0L
    private var deviceId: Int? = null
    private val held = mutableMapOf<String, Double>()
    private val blocked = mutableSetOf<String>()
    private var throttleEpoch: Int? = null
    private var braking = false
    private val expire = Runnable { cancel() }
    private val heartbeat = Runnable {
        // Some pads only report changes. Confirm the device is still there even
        // while a trigger is held steady; never replay an old down after removal.
        if (deviceId?.let { manager.getInputDevice(it) } == null) cancel() else publish()
    }

    init {
        manager.registerInputDeviceListener(this, handler)
        channel.setMethodCallHandler { call, result ->
            when (call.method) {
                "open" -> {
                    cancel()
                    result.success(mapOf("generation" to generation, "bindings" to prefs.getString("bindings", null)))
                }
                "save" -> {
                    val json = call.arguments as? String
                    if (json != null) prefs.edit().putString("bindings", json).apply()
                    result.success(json != null)
                }
                else -> result.notImplemented()
            }
        }
    }

    fun dispose() {
        manager.unregisterInputDeviceListener(this)
        cancel()
        channel.setMethodCallHandler(null)
    }

    override fun onInputDeviceAdded(id: Int) = Unit
    override fun onInputDeviceChanged(id: Int) {
        if (id == deviceId) cancel()
    }
    override fun onInputDeviceRemoved(id: Int) {
        // A hardware keyboard can own either pedal too.
        cancel()
        if (id == deviceId) {
            blocked.clear()
            deviceId = null
        }
    }

    fun cancel() {
        handler.removeCallbacks(heartbeat)
        handler.removeCallbacks(expire)
        blocked.addAll(held.keys)
        held.clear()
        val engine = EngineControlRegistry.current()
        // Never use epoch -1 here: that would abort an automatic pull.
        throttleEpoch?.let { engine?.setThrottle(0f, it) }
        if (braking) engine?.setBrake(0.0)
        braking = false
        throttleEpoch = null
        channel.invokeMethod("cancel", ++generation)
    }

    fun beforeTouch(throttle: Boolean) {
        // The touch gesture wins. Its subsequent refreshes/releases belong to
        // the original touch path, not to this controller's watchdog.
        if (if (throttle) throttleEpoch != null else braking) cancel()
    }

    /** Called only for tagged engine/controls commands. Brake gets the same
     * short lease as throttle, even if the Flutter isolate stops responding. */
    fun pedal(throttle: Boolean, args: Map<*, *>, resumed: Boolean) {
        if ((args["generation"] as? Number)?.toLong() != generation) return
        val epoch = (args["epoch"] as? Number)?.toInt() ?: return
        val value = (args[if (throttle) "demand" else "nm"] as? Number)?.toDouble() ?: return
        val engine = EngineControlRegistry.current() ?: return
        if (epoch < 0 || !value.isFinite()) return
        if (value > 0) {
            val sent = (args["sent"] as? Number)?.toLong() ?: return
            if (!resumed || !activity.hasWindowFocus() || System.currentTimeMillis() - sent !in 0L..300L) {
                cancel()
                return
            }
            if (!throttle && engine.controls()["throttleEpoch"] != epoch) {
                cancel()
                return
            }
            handler.removeCallbacks(expire)
            handler.postDelayed(expire, 350L)
        }
        if (throttle) {
            if (value <= 0 && throttleEpoch != epoch) return
            throttleEpoch = if (value > 0) epoch else null
            engine.setThrottle(value.coerceIn(0.0, 1.0).toFloat(), epoch)
        } else {
            if (value <= 0 && !braking) return
            braking = value > 0
            engine.setBrake(value.coerceIn(0.0, 16.0))
        }
        if (!braking && throttleEpoch == null) handler.removeCallbacks(expire)
    }

    private fun publish() {
        handler.removeCallbacks(heartbeat)
        channel.invokeMethod("input", mapOf(
            "generation" to generation, "sent" to System.currentTimeMillis(), "buttons" to held.toMap()
        ))
        if (held.isNotEmpty()) handler.postDelayed(heartbeat, 120L)
    }

    private fun update(id: Int, button: String, value: Double): Boolean {
        if (id != deviceId) {
            if (held.isNotEmpty() || value == 0.0) return false
            blocked.clear()
            deviceId = id
        }
        if (value == 0.0) {
            blocked.remove(button)
            return held.remove(button) != null
        }
        if (button in blocked || held[button] == value) return false
        held[button] = value
        return true
    }

    fun key(event: KeyEvent): Boolean {
        val device = event.device ?: return false
        if (!event.isFromSource(InputDevice.SOURCE_GAMEPAD) &&
            !device.supportsSource(InputDevice.SOURCE_GAMEPAD) &&
            !device.supportsSource(InputDevice.SOURCE_JOYSTICK)) return false
        val code = event.keyCode
        val button = when (code) {
            in KeyEvent.KEYCODE_BUTTON_A..KeyEvent.KEYCODE_BUTTON_MODE,
            in KeyEvent.KEYCODE_BUTTON_1..KeyEvent.KEYCODE_BUTTON_16 ->
                KeyEvent.keyCodeToString(code).removePrefix("KEYCODE_BUTTON_")
            in KeyEvent.KEYCODE_DPAD_UP..KeyEvent.KEYCODE_DPAD_RIGHT ->
                KeyEvent.keyCodeToString(code).removePrefix("KEYCODE_DPAD_")
            else -> return false
        }
        // Many controllers emit both a digital click and the travel axis.
        if ((button == "R2" && device.hasAxis(MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_GAS)) ||
            (button == "L2" && device.hasAxis(MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_BRAKE))) return true
        if (event.isCanceled) cancel()
        else if (event.action == KeyEvent.ACTION_UP || (event.action == KeyEvent.ACTION_DOWN &&
                event.repeatCount == 0 && SystemClock.uptimeMillis() - event.eventTime <= 300)) {
            if (update(event.deviceId, button, if (event.action == KeyEvent.ACTION_UP) 0.0 else 1.0)) publish()
        }
        return true
    }

    private fun InputDevice.hasAxis(a: Int, b: Int) = getMotionRange(a) != null || getMotionRange(b) != null

    fun motion(event: MotionEvent): Boolean {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK) || event.action != MotionEvent.ACTION_MOVE) return false
        if (SystemClock.uptimeMillis() - event.eventTime > 300) {
            cancel()
            return true
        }
        val device = event.device ?: return false
        var changed = false
        fun report(name: String, value: Double) {
            if (update(event.deviceId, name, value)) changed = true
        }
        fun trigger(name: String, axis: Int, fallback: Int) {
            if (!device.hasAxis(axis, fallback)) return
            val raw = maxOf(event.getAxisValue(axis), event.getAxisValue(fallback))
            report(name, if (!raw.isFinite() || raw < .04f) 0.0 else raw.coerceAtMost(1f).toDouble())
        }
        trigger("R2", MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_GAS)
        trigger("L2", MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_BRAKE)
        fun hat(axis: Int, negative: String, positive: String) {
            if (device.getMotionRange(axis) == null) return
            val v = event.getAxisValue(axis)
            report(negative, if (v < -.5f) 1.0 else 0.0)
            report(positive, if (v > .5f) 1.0 else 0.0)
        }
        hat(MotionEvent.AXIS_HAT_X, "LEFT", "RIGHT")
        hat(MotionEvent.AXIS_HAT_Y, "UP", "DOWN")
        if (changed) publish()
        return true
    }
}
