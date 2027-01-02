package com.example.cylinderworks.engine

import java.util.concurrent.locks.ReentrantLock
import kotlin.concurrent.withLock

/**
 * Bridges Flutter control requests to whichever EngineRendererView is alive.
 * The platform view registers itself on creation and unregisters on dispose.
 */
object EngineControlRegistry {

    interface Controller {
        fun setEngine(engineId: Int): Boolean
        fun setRpm(rpm: Float, activeOnly: Boolean)
        fun setThrottle(demand: Float, epoch: Int)
        fun setIdle(mechanical: Boolean, screw: Double)
        fun setAssembled(assembled: Boolean)
        fun setFault(fault: Int)
        fun resetCold()
        fun setConfig(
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
        fun setTune(tune: EngineTune): Map<String, Any?>
        fun setBrake(nm: Double)
        fun setPull(active: Boolean, nm: Double)
        fun rebuild()
        fun setHealth(
            wear: Double,
            fouling: Double,
            knocks: Int,
            knockDamage: Double,
            overRevDamage: Double,
            heatDamage: Double,
        )
        fun setCylinderHealth(
            slot: Int,
            wear: Double,
            fouling: Double,
            knocks: Int,
            knockDamage: Double,
            overRevDamage: Double,
            heatDamage: Double,
        )
        fun setFocusCylinder(slot: Int)
        fun setCylinderAngleDegrees(slot: Int, degrees: Float)
        fun flush()
        fun setPaused(paused: Boolean)
        fun setAudioEnabled(enabled: Boolean)
        fun setTimeScale(scale: Float)
        fun setCameraPreset(preset: Int)
        fun setPartVisible(part: Int, visible: Boolean)
        fun setAngleDegrees(degrees: Float)
        fun controls(): Map<String, Any?>

        // Adaptive resolution.
        fun setResolutionScaleLocked(locked: Boolean)
        fun setResolutionScale(scale: Float)

        // Ground-plane movement of the whole assembly.
        fun moveAssembly(dx: Float, dy: Float)
        fun resetAssembly()
        fun setMoveMode(on: Boolean)

        // Spatial workbench controls.
        fun setViewportInsets(left: Float, top: Float, right: Float, bottom: Float)
        fun setClipZ(z: Float)
        fun handCrank(deltaDegrees: Float)
        fun pickPart(nx: Float, ny: Float): Int
        fun setSelection(part: Int, cylinder: Int, group: Int)
        fun benchFocus(target: Int, animate: Boolean)
        fun benchCommand(json: String): String
        fun setAssemblyJson(json: String): String
        fun getAssemblyJson(): String
        fun servicePart(action: Int)
        fun runShopDiagnostics(): String

        // Camera
        fun orbit(dx: Float, dy: Float)
        fun pan(dx: Float, dy: Float)
        fun zoom(delta: Float)
        fun resetCamera()
    }

    private val lock = ReentrantLock()
    private var controller: Controller? = null
    private var pickListener: ((Int) -> Unit)? = null

    fun register(controller: Controller) {
        lock.withLock { this.controller = controller }
    }

    fun unregister(controller: Controller) {
        lock.withLock {
            if (this.controller === controller) {
                this.controller = null
            }
        }
    }

    fun setPartPickListener(listener: ((Int) -> Unit)?) {
        lock.withLock { this.pickListener = listener }
    }

    fun notifyPartPicked(part: Int) {
        val listener = lock.withLock { this.pickListener }
        listener?.invoke(part)
    }

    fun current(): Controller? = lock.withLock { controller }
}
