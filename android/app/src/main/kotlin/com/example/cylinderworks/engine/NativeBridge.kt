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
    external fun nativeSetThermal(handle: Long, status: Int, headroom: Float)
    external fun nativeGetDiagnostics(handle: Long): Map<String, Any?>?

    external fun nativeLoadStaticAssembly(handle: Long, buffer: java.nio.ByteBuffer, size: Int, engineId: Int): Boolean
    external fun nativeSetEngine(handle: Long, engineId: Int): Boolean

    // Interactive evaluation controls.
    external fun nativeSetTimeScale(handle: Long, scale: Float)
    external fun nativeSetCameraPreset(handle: Long, preset: Int)
    external fun nativeSetRpm(handle: Long, rpm: Float, activeOnly: Boolean)
    external fun nativeSetThrottle(handle: Long, demand: Float, epoch: Int)
    external fun nativeSetIdle(handle: Long, mechanical: Boolean, screw: Double)
    external fun nativeSetAssembled(handle: Long, assembled: Boolean)
    external fun nativeSetFault(handle: Long, fault: Int)
    external fun nativeResetCold(handle: Long)
    external fun nativeSetConfig(
        handle: Long,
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
    )
    external fun nativeSetTune(
        handle: Long,
        carbMm: Double,
        pilotPct: Double,
        mainPct: Double,
        advanceDeg: Double,
        flywheelKg: Double,
        reedPct: Double,
        coolingPct: Double,
    )
    external fun nativeSetBrake(handle: Long, nm: Double)
    external fun nativeSetPull(handle: Long, active: Boolean, nm: Double)
    external fun nativeRebuild(handle: Long)
    external fun nativeSetHealth(
        handle: Long,
        wear: Double,
        fouling: Double,
        knocks: Int,
        knockDamage: Double,
        overRevDamage: Double,
        heatDamage: Double,
    )
    external fun nativeSetCylinderHealth(
        handle: Long,
        slot: Int,
        wear: Double,
        fouling: Double,
        knocks: Int,
        knockDamage: Double,
        overRevDamage: Double,
        heatDamage: Double,
    )
    external fun nativeSetFocusCylinder(handle: Long, slot: Int)
    external fun nativeSetCylinderAngleDegrees(handle: Long, slot: Int, degrees: Float)
    external fun nativeSetPaused(handle: Long, paused: Boolean)
    external fun nativeSetAudioEnabled(handle: Long, enabled: Boolean)
    external fun nativeWantsAudio(handle: Long): Boolean
    external fun nativeSetAudioFocused(handle: Long, focused: Boolean)
    external fun nativeSetPartVisible(handle: Long, part: Int, visible: Boolean)
    external fun nativeSetAngleDegrees(handle: Long, degrees: Float)
    external fun nativeMoveAssembly(handle: Long, dx: Float, dy: Float)
    external fun nativeResetAssembly(handle: Long)
    external fun nativeSetViewportInsets(handle: Long, left: Float, top: Float, right: Float, bottom: Float)
    external fun nativeSetClipZ(handle: Long, z: Float)
    external fun nativeHandCrank(handle: Long, deltaDegrees: Float)
    external fun nativePickPart(handle: Long, nx: Float, ny: Float): Int
    external fun nativeSetSelection(handle: Long, part: Int, cylinder: Int, group: Int)
    external fun nativeBenchFocus(handle: Long, target: Int, animate: Boolean)
    external fun nativeBenchCommand(handle: Long, json: String): String
    external fun nativeWorkshopState(handle: Long): String
    external fun nativeRestoreWorkshopState(handle: Long, json: String): Boolean
    external fun nativeSetAssemblyJson(handle: Long, json: String)
    external fun nativeGetAssemblyJson(handle: Long): String
    external fun nativeServicePart(handle: Long, action: Int)
    external fun nativeRunShopDiagnostics(handle: Long): String
    external fun nativeGetControls(handle: Long): Map<String, Any?>?

    // Adaptive resolution.
    external fun nativeSetResolutionScaleLocked(handle: Long, locked: Boolean)
    external fun nativeSetResolutionScale(handle: Long, scale: Float)
}
