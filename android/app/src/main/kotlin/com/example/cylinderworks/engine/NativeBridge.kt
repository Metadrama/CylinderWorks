package com.example.cylinderworks.engine

object NativeBridge {
    init {
        System.loadLibrary("engine_renderer")
    }

    external fun nativeCreateRenderer(): Long
    external fun nativeDestroyRenderer(handle: Long)
    external fun nativeSetSurface(handle: Long, surface: android.view.Surface?): Boolean
    external fun nativeClearSurface(handle: Long)
    external fun nativeResize(handle: Long, width: Int, height: Int)
    external fun nativeStart(handle: Long)
    external fun nativeStop(handle: Long)
    external fun nativeOrbit(handle: Long, dx: Float, dy: Float)
    external fun nativePan(handle: Long, dx: Float, dy: Float)
    external fun nativeZoom(handle: Long, delta: Float)
    external fun nativeResetCamera(handle: Long)
    external fun nativeSetPreferredFps(handle: Long, fps: Int)
    external fun nativeGetDiagnostics(handle: Long): Map<String, Any?>?

    external fun nativeLoadCrankshaft(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean
    external fun nativeLoadPiston(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean
    external fun nativeLoadConnectingRod(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean
    external fun nativeLoadStaticAssembly(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean
    external fun nativeLoadWristPin(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean
    external fun nativeLoadDrivingGear(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean
    external fun nativeLoadCamTrain(handle: Long, buffer: java.nio.ByteBuffer, size: Int): Boolean

    // Interactive evaluation controls.
    external fun nativeSetRpm(handle: Long, rpm: Float)
    external fun nativeSetPaused(handle: Long, paused: Boolean)
    external fun nativeSetPartVisible(handle: Long, part: Int, visible: Boolean)
    external fun nativeSetAngleDegrees(handle: Long, degrees: Float)
    external fun nativeMoveAssembly(handle: Long, dx: Float, dy: Float)
    external fun nativeResetAssembly(handle: Long)
    external fun nativeGetControls(handle: Long): Map<String, Any?>?

    // Adaptive resolution.
    external fun nativeSetResolutionScaleLocked(handle: Long, locked: Boolean)
    external fun nativeSetResolutionScale(handle: Long, scale: Float)
}
