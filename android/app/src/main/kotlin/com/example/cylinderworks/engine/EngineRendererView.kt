package com.example.cylinderworks.engine

import android.content.Context
import android.graphics.PointF
import android.os.SystemClock
import android.util.Log
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewConfiguration
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner
import io.flutter.plugin.platform.PlatformView
import java.nio.ByteBuffer
import kotlin.math.hypot
import kotlin.math.ln

private enum class InteractionMode {
    NONE,
    ORBIT,
    PAN
}

class EngineRendererView(private val context: Context, private val lifecycle: Lifecycle) :
    PlatformView, SurfaceHolder.Callback, EngineDiagnosticsRegistry.Provider {

    companion object {
        private const val TAG = "EngineRendererView"
        private const val CUTAWAY_4T_ASSET = "flutter_assets/assets/3d/cutaway.glb"
        private const val CUTAWAY_2T_ASSET = "flutter_assets/assets/3d/cutaway_2t.glb"
    }

    private val surfaceView: SurfaceView
    private val scaleDetector: ScaleGestureDetector
    private var interactionMode = InteractionMode.NONE
    private var lastSingleTouch = PointF()
    private var panAnchor = PointF()
    private var moveMode = false
    private val touchSlop = ViewConfiguration.get(context).scaledTouchSlop.toFloat()
    private var tapDownX = 0f
    private var tapDownY = 0f
    private var tapDownMs = 0L
    private var tapCandidate = false

    private var rendererHandle = NativeBridge.nativeCreateRenderer()
    private val audio = EngineAudioFocus(context, lifecycle, rendererHandle)
    private val thermal = EngineThermal(context, lifecycle, rendererHandle)
    // Two-stroke is the featured preset; surface recreation restores the selection.
    private var selectedEngine = 1

    private val store = EngineStore(
        context.applicationContext.getSharedPreferences("engine", Context.MODE_PRIVATE)
    )
    // Wear/damage persists per engine and cylinder slot across restarts and
    // count changes; the native core keeps the same slots while switching.
    private val health = Array(2) { engineId ->
        Array(5) { slot -> store.loadHealth(engineId, slot) }
    }
    private val savedHealth = Array(2) { engineId ->
        Array(5) { slot -> health[engineId][slot] }
    }
    private val healthRestored = BooleanArray(2)
    private var lastHealthSave = 0L
    private var surfaceReady = false
    private val lifecycleObserver = object : DefaultLifecycleObserver {
        override fun onResume(owner: LifecycleOwner) {
            if (rendererHandle != 0L && surfaceReady) {
                NativeBridge.nativeStart(rendererHandle)
                audio.refresh()
            }
        }
        override fun onPause(owner: LifecycleOwner) {
            NativeBridge.nativeStop(rendererHandle)
            NativeBridge.nativeSetThrottle(rendererHandle, 0f, -1)
            flush()
        }
        override fun onStop(owner: LifecycleOwner) {
            // Also cancel if the activity stops without destroying the surface.
            NativeBridge.nativeSetThrottle(rendererHandle, 0f, -1)
            flush()
        }
    }

    private val controlAdapter = object : EngineControlRegistry.Controller {
        override fun setEngine(engineId: Int): Boolean {
            if (rendererHandle == 0L) return false
            // Capture the outgoing engine before switching; native preserves its
            // health across the switch, and this keeps the persisted copy current.
            NativeBridge.nativeGetControls(rendererHandle)?.let { syncHealth(it) }
            val ok = NativeBridge.nativeSetEngine(rendererHandle, engineId)
            if (ok) {
                selectedEngine = engineId
                if (engineId in 0..1 && !healthRestored[engineId]) applyHealth(engineId)
                audio.refresh(allowRequest = false)
            }
            return ok
        }
        override fun setIdle(mechanical: Boolean, screw: Double) {
            if (rendererHandle != 0L) NativeBridge.nativeSetIdle(rendererHandle, mechanical, screw)
        }
        override fun setAssembled(assembled: Boolean) {
            if (rendererHandle != 0L) NativeBridge.nativeSetAssembled(rendererHandle, assembled)
        }
        override fun setThrottle(demand: Float, epoch: Int) {
            if (rendererHandle != 0L) NativeBridge.nativeSetThrottle(rendererHandle, demand, epoch)
        }
        override fun setRpm(rpm: Float, activeOnly: Boolean) {
            if (rendererHandle == 0L) return
            NativeBridge.nativeSetRpm(rendererHandle, rpm, activeOnly)
            if (!activeOnly) audio.refresh(allowRequest = rpm > 0f, userPlay = rpm > 0f)
        }
        override fun setFault(fault: Int) {
            if (rendererHandle != 0L) NativeBridge.nativeSetFault(rendererHandle, fault)
        }
        override fun resetCold() {
            if (rendererHandle == 0L) return
            NativeBridge.nativeResetCold(rendererHandle)
            audio.refresh(allowRequest = false)
        }
        override fun setConfig(
            bore: Double,
            stroke: Double,
            rod: Double,
            compression: Double,
            exhaustTiming: Double,
            transferTiming: Double,
            reedLift: Double,
            cylinders: Int,
            maxMeanPistonSpeed: Double,
            pipeLength: Double,
        ) {
            if (rendererHandle == 0L) return
            NativeBridge.nativeSetConfig(
                rendererHandle, bore, stroke, rod, compression,
                exhaustTiming, transferTiming, reedLift, cylinders,
                maxMeanPistonSpeed, pipeLength,
            )
            // Persist the clamped values reported by the native core.
            NativeBridge.nativeGetControls(rendererHandle)?.let { snapshot ->
                store.configFromSnapshot(snapshot)?.let(store::saveConfig)
                syncHealth(snapshot)
                persistHealth()
            }
            audio.refresh(allowRequest = false)
        }
        override fun setTune(tune: EngineTune): Map<String, Any?> {
            if (rendererHandle == 0L) return emptyMap()
            applyTune(tune)
            val snapshot = controls()
            EngineTune.fromMap(snapshot)?.let(store::saveTune)
            audio.refresh(allowRequest = false)
            return snapshot
        }
        override fun setBrake(nm: Double) {
            if (rendererHandle != 0L) NativeBridge.nativeSetBrake(rendererHandle, nm)
        }
        override fun setPull(active: Boolean, nm: Double) {
            if (rendererHandle == 0L || (active && lifecycle.currentState != Lifecycle.State.RESUMED)) return
            NativeBridge.nativeSetPull(rendererHandle, active, nm)
            audio.refresh(allowRequest = active, userPlay = active)
        }
        override fun rebuild() {
            if (rendererHandle == 0L) return
            NativeBridge.nativeRebuild(rendererHandle)
            NativeBridge.nativeGetControls(rendererHandle)?.let { snapshot ->
                val id = ((snapshot["engineId"] as? Number)?.toInt() ?: 0).coerceIn(0, 1)
                if (id == 1) {
                    for (slot in 0 until 5) health[1][slot] = EngineStore.Health()
                } else {
                    health[0][0] = EngineStore.Health()
                }
                healthRestored[id] = true
                syncHealth(snapshot)
                persistHealth(force = true)
            }
            audio.refresh(allowRequest = false)
        }
        override fun setHealth(
            wear: Double,
            fouling: Double,
            knocks: Int,
            knockDamage: Double,
            overRevDamage: Double,
            heatDamage: Double,
        ) {
            if (rendererHandle == 0L) return
            NativeBridge.nativeSetHealth(
                rendererHandle, wear, fouling, knocks, knockDamage, overRevDamage, heatDamage,
            )
            val snapshot = NativeBridge.nativeGetControls(rendererHandle) ?: return
            val id = ((snapshot["engineId"] as? Number)?.toInt() ?: 0).coerceIn(0, 1)
            healthRestored[id] = true
            syncHealth(snapshot)
            persistHealth(force = true)
        }
        override fun setCylinderHealth(
            slot: Int,
            wear: Double,
            fouling: Double,
            knocks: Int,
            knockDamage: Double,
            overRevDamage: Double,
            heatDamage: Double,
        ) {
            if (rendererHandle == 0L) return
            val index = slot.coerceIn(0, 4)
            NativeBridge.nativeSetCylinderHealth(
                rendererHandle, index, wear, fouling, knocks, knockDamage, overRevDamage, heatDamage,
            )
            val snapshot = NativeBridge.nativeGetControls(rendererHandle) ?: return
            val id = ((snapshot["engineId"] as? Number)?.toInt() ?: 0).coerceIn(0, 1)
            healthRestored[id] = true
            if (id == 1) {
                health[1][index] = EngineStore.Health(
                    wear.coerceIn(0.0, 1.0), fouling.coerceIn(0.0, 1.0), knocks.coerceAtLeast(0),
                    knockDamage.coerceIn(0.0, 1.0), overRevDamage.coerceIn(0.0, 1.0),
                    heatDamage.coerceIn(0.0, 1.0),
                )
            }
            syncHealth(snapshot)
            persistHealth(force = true)
        }
        override fun setFocusCylinder(slot: Int) {
            if (rendererHandle != 0L) NativeBridge.nativeSetFocusCylinder(rendererHandle, slot)
        }
        override fun setCylinderAngleDegrees(slot: Int, degrees: Float) {
            if (rendererHandle != 0L) {
                NativeBridge.nativeSetCylinderAngleDegrees(rendererHandle, slot, degrees)
            }
        }
        override fun flush() = this@EngineRendererView.flush()
        override fun setAudioEnabled(enabled: Boolean) {
            if (rendererHandle != 0L) audio.setEnabled(enabled)
        }
        override fun setTimeScale(scale: Float) {
            if (rendererHandle != 0L) NativeBridge.nativeSetTimeScale(rendererHandle, scale)
        }
        override fun setCameraPreset(preset: Int) {
            if (rendererHandle != 0L) NativeBridge.nativeSetCameraPreset(rendererHandle, preset)
        }
        override fun setPaused(paused: Boolean) = this@EngineRendererView.setPaused(paused)
        override fun setPartVisible(part: Int, visible: Boolean) =
            this@EngineRendererView.setPartVisible(part, visible)
        override fun setAngleDegrees(degrees: Float) =
            this@EngineRendererView.setAngleDegrees(degrees)
        override fun controls(): Map<String, Any?> = this@EngineRendererView.controls()

        override fun setResolutionScaleLocked(locked: Boolean) =
            this@EngineRendererView.setResolutionScaleLocked(locked)

        override fun setResolutionScale(scale: Float) =
            this@EngineRendererView.setResolutionScale(scale)

        override fun moveAssembly(dx: Float, dy: Float) =
            this@EngineRendererView.moveAssembly(dx, dy)

        override fun resetAssembly() = this@EngineRendererView.resetAssembly()

        override fun setMoveMode(on: Boolean) = this@EngineRendererView.setMoveMode(on)

        override fun setViewportInsets(left: Float, top: Float, right: Float, bottom: Float) {
            if (rendererHandle != 0L) {
                NativeBridge.nativeSetViewportInsets(rendererHandle, left, top, right, bottom)
            }
        }

        override fun setClipZ(z: Float) {
            if (rendererHandle != 0L) NativeBridge.nativeSetClipZ(rendererHandle, z)
        }

        override fun handCrank(deltaDegrees: Float) {
            if (rendererHandle != 0L) NativeBridge.nativeHandCrank(rendererHandle, deltaDegrees)
        }

        override fun pickPart(nx: Float, ny: Float): Int =
            if (rendererHandle != 0L) NativeBridge.nativePickPart(rendererHandle, nx, ny) else -1

        override fun setAssemblyJson(json: String): String {
            if (rendererHandle == 0L) return "{}"
            NativeBridge.nativeSetAssemblyJson(rendererHandle, json)
            return NativeBridge.nativeGetAssemblyJson(rendererHandle)
        }

        override fun getAssemblyJson(): String =
            if (rendererHandle != 0L) NativeBridge.nativeGetAssemblyJson(rendererHandle) else "{}"

        override fun servicePart(action: Int) {
            if (rendererHandle != 0L) NativeBridge.nativeServicePart(rendererHandle, action)
        }

        override fun runShopDiagnostics(): String =
            if (rendererHandle != 0L) NativeBridge.nativeRunShopDiagnostics(rendererHandle) else "{}"

        override fun orbit(dx: Float, dy: Float) {
            if (rendererHandle != 0L) NativeBridge.nativeOrbit(rendererHandle, dx, dy)
        }

        override fun pan(dx: Float, dy: Float) {
            if (rendererHandle != 0L) NativeBridge.nativePan(rendererHandle, dx, dy)
        }

        override fun zoom(delta: Float) {
            if (rendererHandle != 0L) NativeBridge.nativeZoom(rendererHandle, delta)
        }

        override fun resetCamera() {
            if (rendererHandle != 0L) NativeBridge.nativeResetCamera(rendererHandle)
        }
    }

    init {
        // Restore the configured two-stroke geometry before any engine is
        // selected so the first cutaway build and solver use it.
        store.loadConfig()?.let { config ->
            NativeBridge.nativeSetConfig(
                rendererHandle, config.bore, config.stroke, config.rod,
                config.compression, config.exhaustTiming, config.transferTiming,
                config.reedLift, config.cylinders,
                config.maxMeanPistonSpeed, config.pipeLength,
            )
        }
        store.loadTune()?.let(::applyTune)
        lifecycle.addObserver(lifecycleObserver)
        EngineDiagnosticsRegistry.register(this)
        EngineControlRegistry.register(controlAdapter)

        surfaceView = object : SurfaceView(context) {
            override fun onTouchEvent(event: MotionEvent): Boolean {
                handleTouch(event)
                return true
            }
        }

        surfaceView.holder.addCallback(this)
        surfaceView.holder.setFormat(android.graphics.PixelFormat.OPAQUE)
        surfaceView.setZOrderOnTop(false)
        surfaceView.keepScreenOn = true

        scaleDetector = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
            override fun onScale(detector: ScaleGestureDetector): Boolean {
                if (rendererHandle == 0L) return false
                val scaleFactor = detector.scaleFactor
                if (!scaleFactor.isNaN() && scaleFactor > 0f) {
                    // Natural log keeps zoom symmetric around 1.0.
                    NativeBridge.nativeZoom(rendererHandle, ln(scaleFactor.toDouble()).toFloat())
                    return true
                }
                return false
            }
        })

    }

    override fun getView(): View = surfaceView

    override fun dispose() {
        flush()
        lifecycle.removeObserver(lifecycleObserver)
        surfaceView.holder.removeCallback(this)
        EngineDiagnosticsRegistry.unregister(this)
        EngineControlRegistry.unregister(controlAdapter)
        thermal.dispose()
        audio.dispose()
        val handle = rendererHandle
        rendererHandle = 0
        // Native destruction closes AAudio and joins all workers before releasing EGL.
        NativeBridge.nativeDestroyRenderer(handle)
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        if (rendererHandle == 0L) return
        val attached = NativeBridge.nativeSetSurface(rendererHandle, holder.surface)
        if (!attached) {
            Log.e(TAG, "Failed to attach renderer surface")
            return
        }

        // Validate and upload both presets sequentially on this graphics context
        // before the render thread starts. Switching later is CPU-side only.
        val loaded4 = loadCutaway(CUTAWAY_4T_ASSET, 0)
        val loaded2 = loadCutaway(CUTAWAY_2T_ASSET, 1)
        val target = when {
            selectedEngine == 1 && loaded2 -> 1
            selectedEngine == 0 && loaded4 -> 0
            loaded4 -> 0
            loaded2 -> 1
            else -> -1
        }
        if (target >= 0) {
            if (NativeBridge.nativeSetEngine(rendererHandle, target)) {
                selectedEngine = target
                if (!healthRestored[target]) applyHealth(target)
            } else {
                Log.e(TAG, "Failed to select engine $target")
            }
        }
        NativeBridge.nativeSetPreferredFps(rendererHandle, 120)
        surfaceReady = true
        thermal.setSurfaceReady(true)
        if (lifecycle.currentState == Lifecycle.State.RESUMED) NativeBridge.nativeStart(rendererHandle)
        audio.setSurfaceReady(true)
    }

    private fun loadCutaway(asset: String, engineId: Int): Boolean {
        return try {
            val bytes = context.assets.open(asset).use { it.readBytes() }
            val buffer = ByteBuffer.allocateDirect(bytes.size)
            buffer.put(bytes)
            buffer.rewind()
            val ok = NativeBridge.nativeLoadStaticAssembly(rendererHandle, buffer, bytes.size, engineId)
            if (!ok) Log.e(TAG, "Failed to load $asset (engine $engineId)")
            ok
        } catch (e: Exception) {
            Log.e(TAG, "Asset load exception for $asset", e)
            false
        }
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        if (rendererHandle == 0L) return
        NativeBridge.nativeResize(rendererHandle, width, height)
        thermal.setSurfaceReady(width > 0 && height > 0)
        audio.setSurfaceReady(width > 0 && height > 0)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        if (rendererHandle == 0L) return
        flush()
        surfaceReady = false
        thermal.setSurfaceReady(false)
        audio.setSurfaceReady(false)
        NativeBridge.nativeStop(rendererHandle)
        NativeBridge.nativeClearSurface(rendererHandle)
    }

    override fun diagnostics(): Map<String, Any?>? {
        if (rendererHandle == 0L) return null
        return NativeBridge.nativeGetDiagnostics(rendererHandle)?.toMutableMap()
    }

    // --- EngineControlRegistry.Controller ---------------------------------

    fun setPaused(paused: Boolean) {
        if (rendererHandle == 0L) return
        NativeBridge.nativeSetPaused(rendererHandle, paused)
        audio.refresh(userPlay = !paused)
    }

    fun setPartVisible(part: Int, visible: Boolean) {
        if (rendererHandle != 0L) NativeBridge.nativeSetPartVisible(rendererHandle, part, visible)
    }

    fun setAngleDegrees(degrees: Float) {
        if (rendererHandle != 0L) NativeBridge.nativeSetAngleDegrees(rendererHandle, degrees)
    }

    fun setResolutionScaleLocked(locked: Boolean) {
        if (rendererHandle != 0L) NativeBridge.nativeSetResolutionScaleLocked(rendererHandle, locked)
    }

    fun setResolutionScale(scale: Float) {
        if (rendererHandle != 0L) NativeBridge.nativeSetResolutionScale(rendererHandle, scale)
    }

    fun moveAssembly(dx: Float, dy: Float) {
        if (rendererHandle != 0L) NativeBridge.nativeMoveAssembly(rendererHandle, dx, dy)
    }

    fun resetAssembly() {
        if (rendererHandle != 0L) NativeBridge.nativeResetAssembly(rendererHandle)
    }

    fun setMoveMode(on: Boolean) {
        moveMode = on
    }

    fun controls(): Map<String, Any?> {
        if (rendererHandle == 0L) return emptyMap()
        val snapshot = NativeBridge.nativeGetControls(rendererHandle)?.toMutableMap() ?: return emptyMap()
        if (audio.interrupted) snapshot["audioAvailable"] = false
        syncHealth(snapshot)
        persistHealth()
        return snapshot
    }

    private fun applyTune(tune: EngineTune) {
        NativeBridge.nativeSetTune(
            rendererHandle, tune.carbMm, tune.pilotPct, tune.mainPct,
            tune.advanceDeg, tune.flywheelKg, tune.reedPct, tune.coolingPct,
        )
    }

    private fun applyHealth(engineId: Int) {
        if (rendererHandle == 0L || engineId !in 0..1) return
        if (engineId == 1) {
            // Apply every slot, including currently hidden ones, so a later
            // cylinder-count change carries their stored damage.
            for (slot in 0 until 5) {
                val h = health[1][slot]
                NativeBridge.nativeSetCylinderHealth(
                    rendererHandle, slot, h.wear, h.fouling, h.knocks,
                    h.knockDamage, h.overRevDamage, h.heatDamage,
                )
            }
        } else {
            val h = health[0][0]
            NativeBridge.nativeSetHealth(
                rendererHandle, h.wear, h.fouling, h.knocks,
                h.knockDamage, h.overRevDamage, h.heatDamage,
            )
        }
        healthRestored[engineId] = true
    }

    // Keep the in-memory health copy current from native telemetry. Before an
    // engine's persisted health has been restored, native zeros must not
    // overwrite the saved values.
    private fun syncHealth(snapshot: Map<String, Any?>) {
        val engineId = ((snapshot["engineId"] as? Number)?.toInt() ?: 0).coerceIn(0, 1)
        if (!healthRestored[engineId]) return
        fun unit(key: String): Double =
            (snapshot[key] as? Number)?.toDouble()?.takeIf { it.isFinite() }?.coerceIn(0.0, 1.0) ?: 0.0
        fun listUnit(key: String, slot: Int, fallback: Double): Double {
            val list = snapshot[key] as? List<*> ?: return fallback
            val value = (list.getOrNull(slot) as? Number)?.toDouble() ?: return fallback
            return value.takeIf { it.isFinite() }?.coerceIn(0.0, 1.0) ?: fallback
        }
        if (engineId == 1) {
            val count = ((snapshot["cylinders"] as? Number)?.toInt() ?: 1).coerceIn(1, 5)
            val knocksList = snapshot["cylinderKnocks"] as? List<*>
            for (slot in 0 until count) {
                val fallback = slot == 0
                val knocks = (knocksList?.getOrNull(slot) as? Number)?.toInt()
                    ?: if (fallback) ((snapshot["knocks"] as? Number)?.toInt() ?: 0) else 0
                health[1][slot] = EngineStore.Health(
                    wear = listUnit("cylinderWear", slot, if (fallback) unit("wear") else 0.0),
                    fouling = listUnit("cylinderFouling", slot, if (fallback) unit("fouling") else 0.0),
                    knocks = knocks.coerceAtLeast(0),
                    knockDamage = listUnit("cylinderKnockDamage", slot,
                        if (fallback) unit("knockDamage") else 0.0),
                    overRevDamage = listUnit("cylinderOverRevDamage", slot,
                        if (fallback) unit("overRevDamage") else 0.0),
                    heatDamage = listUnit("cylinderHeatDamage", slot,
                        if (fallback) unit("heatDamage") else 0.0),
                )
            }
            return
        }
        health[0][0] = EngineStore.Health(
            wear = unit("wear"),
            fouling = unit("fouling"),
            knocks = ((snapshot["knocks"] as? Number)?.toInt() ?: 0).coerceAtLeast(0),
            knockDamage = unit("knockDamage"),
            overRevDamage = unit("overRevDamage"),
            heatDamage = unit("heatDamage"),
        )
    }

    private fun persistHealth(force: Boolean = false) {
        val now = SystemClock.elapsedRealtime()
        if (!force && now - lastHealthSave < 1000L) return
        var wrote = false
        for (id in 0..1) {
            if (!healthRestored[id]) continue
            val slots = if (id == 1) 0 until 5 else 0..0
            for (slot in slots) {
                if (health[id][slot] != savedHealth[id][slot]) {
                    store.saveHealth(id, slot, health[id][slot])
                    savedHealth[id][slot] = health[id][slot]
                    wrote = true
                }
            }
        }
        if (wrote) lastHealthSave = now
    }

    fun flush() {
        persistHealth(force = true)
    }

    private fun handleTouch(event: MotionEvent) {
        scaleDetector.onTouchEvent(event)

        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                interactionMode = InteractionMode.ORBIT
                lastSingleTouch.set(event.x, event.y)
                tapDownX = event.x
                tapDownY = event.y
                tapDownMs = SystemClock.uptimeMillis()
                tapCandidate = true
            }

            MotionEvent.ACTION_POINTER_DOWN -> {
                tapCandidate = false
                if (event.pointerCount >= 2) {
                    interactionMode = InteractionMode.PAN
                    panAnchor = computeCentroid(event)
                }
            }

            MotionEvent.ACTION_MOVE -> {
                if (rendererHandle == 0L) return
                if (tapCandidate && hypot(event.x - tapDownX, event.y - tapDownY) > touchSlop) {
                    tapCandidate = false
                }

                when (interactionMode) {
                    InteractionMode.ORBIT -> {
                        val dx = event.x - lastSingleTouch.x
                        val dy = event.y - lastSingleTouch.y
                        if (moveMode) {
                            // Drag the whole assembly across the ground plane.
                            NativeBridge.nativeMoveAssembly(rendererHandle, dx, dy)
                        } else {
                            NativeBridge.nativeOrbit(rendererHandle, -dx, -dy)
                        }
                        lastSingleTouch.set(event.x, event.y)
                    }
                    InteractionMode.PAN -> {
                        if (event.pointerCount >= 2) {
                            val centroid = computeCentroid(event)
                            // Keep the anchor current even while pinching, so the
                            // view does not jump when the pinch ends and pan resumes.
                            if (!scaleDetector.isInProgress) {
                                val dx = centroid.x - panAnchor.x
                                val dy = centroid.y - panAnchor.y
                                NativeBridge.nativePan(rendererHandle, dx, dy)
                            }
                            panAnchor = centroid
                        }
                    }
                    else -> Unit
                }
            }

            MotionEvent.ACTION_UP -> {
                if (tapCandidate && !scaleDetector.isInProgress && rendererHandle != 0L &&
                    (SystemClock.uptimeMillis() - tapDownMs) < 300L &&
                    surfaceView.width > 0 && surfaceView.height > 0
                ) {
                    val nx = (event.x / surfaceView.width).coerceIn(0f, 1f)
                    val ny = (event.y / surfaceView.height).coerceIn(0f, 1f)
                    val part = NativeBridge.nativePickPart(rendererHandle, nx, ny)
                    EngineControlRegistry.notifyPartPicked(part)
                }
                tapCandidate = false
                interactionMode = InteractionMode.NONE
            }

            MotionEvent.ACTION_CANCEL -> {
                tapCandidate = false
                interactionMode = InteractionMode.NONE
            }

            MotionEvent.ACTION_POINTER_UP -> {
                if (event.pointerCount - 1 <= 1) {
                    interactionMode = InteractionMode.ORBIT
                    val index = if (event.actionIndex == 0) 1 else 0
                    if (index < event.pointerCount) {
                        lastSingleTouch.set(event.getX(index), event.getY(index))
                    }
                }
            }
        }
    }

    private fun computeCentroid(event: MotionEvent): PointF {
        var sumX = 0f
        var sumY = 0f
        val count = event.pointerCount.coerceAtLeast(1)
        for (i in 0 until count) {
            sumX += event.getX(i)
            sumY += event.getY(i)
        }
        return PointF(sumX / count, sumY / count)
    }
}
