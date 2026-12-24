package com.example.cylinderworks.engine

import java.util.concurrent.locks.ReentrantLock
import kotlin.concurrent.withLock

/**
 * Bridges Flutter control requests to whichever EngineRendererView is alive.
 * The platform view registers itself on creation and unregisters on dispose.
 */
object EngineControlRegistry {

    interface Controller {
        fun setRpm(rpm: Float, activeOnly: Boolean)
        fun setFault(fault: Int)
        fun resetCold()
        fun setPaused(paused: Boolean)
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

        // Camera
        fun orbit(dx: Float, dy: Float)
        fun pan(dx: Float, dy: Float)
        fun zoom(delta: Float)
        fun resetCamera()
    }

    private val lock = ReentrantLock()
    private var controller: Controller? = null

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

    fun current(): Controller? = lock.withLock { controller }
}
