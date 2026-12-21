package com.example.cylinderworks.engine

import android.content.Context
import android.graphics.PointF
import android.util.Log
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import io.flutter.plugin.platform.PlatformView
import java.nio.ByteBuffer
import kotlin.math.ln

private enum class InteractionMode {
    NONE,
    ORBIT,
    PAN
}

class EngineRendererView(private val context: Context) : PlatformView, SurfaceHolder.Callback, EngineDiagnosticsRegistry.Provider {

    companion object {
        private const val TAG = "EngineRendererView"
        private const val ASSET_PREFIX = "flutter_assets/assets/3d/"
    }

    private val surfaceView: SurfaceView
    private val scaleDetector: ScaleGestureDetector
    private var interactionMode = InteractionMode.NONE
    private var lastSingleTouch = PointF()
    private var panAnchor = PointF()
    private var moveMode = false

    private var rendererHandle: Long = 0

    private val controlAdapter = object : EngineControlRegistry.Controller {
        override fun setRpm(rpm: Float) = this@EngineRendererView.setRpm(rpm)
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
    rendererHandle = NativeBridge.nativeCreateRenderer()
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
        surfaceView.holder.removeCallback(this)
        NativeBridge.nativeStop(rendererHandle)
        NativeBridge.nativeClearSurface(rendererHandle)
        EngineDiagnosticsRegistry.unregister(this)
        EngineControlRegistry.unregister(controlAdapter)
        NativeBridge.nativeDestroyRenderer(rendererHandle)
        rendererHandle = 0
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        if (rendererHandle == 0L) return
        val attached = NativeBridge.nativeSetSurface(rendererHandle, holder.surface)
        if (!attached) {
            Log.e(TAG, "Failed to attach renderer surface")
            return
        }

        loadAssets()

        NativeBridge.nativeSetPreferredFps(rendererHandle, 120)
        NativeBridge.nativeStart(rendererHandle)
    }

    private fun loadAssets() {
        val assets = mapOf(
            "piston.glb" to NativeBridge::nativeLoadPiston,
            "crankshaft.glb" to NativeBridge::nativeLoadCrankshaft,
            "connecting_rod.glb" to NativeBridge::nativeLoadConnectingRod,
            "asm_static.glb" to NativeBridge::nativeLoadStaticAssembly,
            "asm_wrist_pin.glb" to NativeBridge::nativeLoadWristPin,
            "asm_driving_gear.glb" to NativeBridge::nativeLoadDrivingGear,
            "asm_cam_train.glb" to NativeBridge::nativeLoadCamTrain
        )

        assets.forEach { (name, loader) ->
            try {
                context.assets.open(ASSET_PREFIX + name).use { stream ->
                    val bytes = stream.readBytes()
                    val buffer = ByteBuffer.allocateDirect(bytes.size)
                    buffer.put(bytes)
                    buffer.rewind()
                    val success = loader(rendererHandle, buffer, bytes.size)
                    if (!success) {
                        Log.e(TAG, "Failed to load engine asset: $name")
                    } else {
                        Log.i(TAG, "Loaded engine asset: $name (${bytes.size} bytes)")
                    }
                }
            } catch (e: Exception) {
                Log.e(TAG, "Asset load exception for $name", e)
            }
        }
        // Frame the whole assembly now that every part is in the scene.
        NativeBridge.nativeResetCamera(rendererHandle)
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        if (rendererHandle == 0L) return
        NativeBridge.nativeResize(rendererHandle, width, height)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        if (rendererHandle == 0L) return
        NativeBridge.nativeStop(rendererHandle)
        NativeBridge.nativeClearSurface(rendererHandle)
    }

    override fun diagnostics(): Map<String, Any?>? {
        if (rendererHandle == 0L) return null
        return NativeBridge.nativeGetDiagnostics(rendererHandle)?.toMutableMap()
    }

    // --- EngineControlRegistry.Controller ---------------------------------

    fun setRpm(rpm: Float) {
        if (rendererHandle != 0L) NativeBridge.nativeSetRpm(rendererHandle, rpm)
    }

    fun setPaused(paused: Boolean) {
        if (rendererHandle != 0L) NativeBridge.nativeSetPaused(rendererHandle, paused)
    }

    fun setPartVisible(part: Int, visible: Boolean) {
        if (rendererHandle != 0L) NativeBridge.nativeSetPartVisible(rendererHandle, part, visible)
        val mask = controls()["visibleMask"]
        Log.i(TAG, "PART_VIS part=$part visible=$visible -> mask=$mask")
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
        return NativeBridge.nativeGetControls(rendererHandle)?.toMutableMap() ?: emptyMap()
    }

    private fun handleTouch(event: MotionEvent) {
        scaleDetector.onTouchEvent(event)

        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                interactionMode = InteractionMode.ORBIT
                lastSingleTouch.set(event.x, event.y)
            }

            MotionEvent.ACTION_POINTER_DOWN -> {
                if (event.pointerCount >= 2) {
                    interactionMode = InteractionMode.PAN
                    panAnchor = computeCentroid(event)
                }
            }

            MotionEvent.ACTION_MOVE -> {
                if (rendererHandle == 0L) return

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

            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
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
