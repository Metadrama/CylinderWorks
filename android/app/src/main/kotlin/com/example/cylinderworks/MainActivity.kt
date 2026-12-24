package com.example.cylinderworks

import android.os.Build
import com.example.cylinderworks.engine.EngineDiagnosticsRegistry
import com.example.cylinderworks.engine.EngineRendererViewFactory
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {
	override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
		super.configureFlutterEngine(flutterEngine)
		flutterEngine
			.platformViewsController
			.registry
			.registerViewFactory("engine/renderer", EngineRendererViewFactory())

		MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "engine/diagnostics")
			.setMethodCallHandler { call, result ->
				when (call.method) {
					"getSnapshot" -> {
						val snapshot = EngineDiagnosticsRegistry.snapshot() ?: mutableMapOf()
						val enriched = snapshot.toMutableMap()
						enriched["deviceManufacturer"] = Build.MANUFACTURER
						enriched["deviceModel"] = Build.MODEL
						enriched["cpuHardware"] = Build.HARDWARE
						if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
							enriched["socModel"] = Build.SOC_MODEL ?: ""
							enriched["socManufacturer"] = Build.SOC_MANUFACTURER ?: ""
						}
						result.success(enriched)
					}
					else -> result.notImplemented()
				}
			}

		MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "engine/controls")
			.setMethodCallHandler { call, result ->
				val controller = com.example.cylinderworks.engine.EngineControlRegistry.current()
				if (controller == null) {
					result.success(null)
					return@setMethodCallHandler
				}
				when (call.method) {
					"setRpm" -> {
						val rpm = (call.argument<Number>("rpm") ?: 0).toFloat()
						controller.setRpm(rpm, call.argument<Boolean>("activeOnly") ?: false)
						result.success(controller.controls())
					}
					"setFault" -> {
						controller.setFault((call.argument<Number>("fault") ?: 0).toInt())
						result.success(controller.controls())
					}
					"resetCold" -> {
						controller.resetCold()
						result.success(controller.controls())
					}
					"setPaused" -> {
						val paused = call.argument<Boolean>("paused") ?: false
						controller.setPaused(paused)
						result.success(controller.controls())
					}
					"setTimeScale" -> {
						controller.setTimeScale((call.argument<Number>("scale") ?: 1.0).toFloat())
						result.success(controller.controls())
					}
					"setCameraPreset" -> {
						controller.setCameraPreset((call.argument<Number>("preset") ?: 0).toInt())
						result.success(controller.controls())
					}
					"setPartVisible" -> {
						val part = (call.argument<Number>("part") ?: -1).toInt()
						val visible = call.argument<Boolean>("visible") ?: true
						controller.setPartVisible(part, visible)
						result.success(controller.controls())
					}
					"setAngleDegrees" -> {
						val degrees = (call.argument<Number>("degrees") ?: 0).toFloat()
						controller.setAngleDegrees(degrees)
						result.success(controller.controls())
					}
					"moveAssembly" -> {
						controller.moveAssembly(
							(call.argument<Number>("dx") ?: 0).toFloat(),
							(call.argument<Number>("dy") ?: 0).toFloat()
						)
						result.success(controller.controls())
					}
					"resetAssembly" -> {
						controller.resetAssembly()
						result.success(controller.controls())
					}
					"setMoveMode" -> {
						controller.setMoveMode(call.argument<Boolean>("on") ?: false)
						result.success(controller.controls())
					}
					"orbit" -> {
						controller.orbit(
							(call.argument<Number>("dx") ?: 0).toFloat(),
							(call.argument<Number>("dy") ?: 0).toFloat()
						)
						result.success(controller.controls())
					}
					"pan" -> {
						controller.pan(
							(call.argument<Number>("dx") ?: 0).toFloat(),
							(call.argument<Number>("dy") ?: 0).toFloat()
						)
						result.success(controller.controls())
					}
					"zoom" -> {
						controller.zoom((call.argument<Number>("delta") ?: 0).toFloat())
						result.success(controller.controls())
					}
					"resetCamera" -> {
						controller.resetCamera()
						result.success(controller.controls())
					}
					"setResolutionScaleLocked" -> {
						val locked = call.argument<Boolean>("locked") ?: true
						controller.setResolutionScaleLocked(locked)
						result.success(controller.controls())
					}
					"setResolutionScale" -> {
						val scale = (call.argument<Number>("scale") ?: 1.0).toFloat()
						controller.setResolutionScale(scale)
						result.success(controller.controls())
					}
					"getControls" -> result.success(controller.controls())
					else -> result.notImplemented()
				}
			}
	}
}
