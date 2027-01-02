package com.example.cylinderworks

import android.os.Build
import android.view.KeyEvent
import android.view.MotionEvent
import com.example.cylinderworks.engine.EngineDiagnosticsRegistry
import com.example.cylinderworks.engine.EngineRendererViewFactory
import com.example.cylinderworks.engine.EngineTune
import com.example.cylinderworks.engine.WorkshopStore
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

class MainActivity : FlutterActivity() {
	private var gamepad: GamepadInput? = null

	override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean =
		(hasWindowFocus() && gamepad?.motion(event) == true) || super.dispatchGenericMotionEvent(event)

	override fun dispatchKeyEvent(event: KeyEvent): Boolean =
		(hasWindowFocus() && gamepad?.key(event) == true) || super.dispatchKeyEvent(event)

	override fun onWindowFocusChanged(hasFocus: Boolean) {
		if (!hasFocus) gamepad?.cancel()
		super.onWindowFocusChanged(hasFocus)
	}

	override fun cleanUpFlutterEngine(flutterEngine: FlutterEngine) {
		gamepad?.dispose()
		gamepad = null
		super.cleanUpFlutterEngine(flutterEngine)
	}

	override fun onPause() {
		gamepad?.cancel()
		val controller = com.example.cylinderworks.engine.EngineControlRegistry.current()
		controller?.setThrottle(0f, -1)
		controller?.flush()
		super.onPause()
	}

	override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
		super.configureFlutterEngine(flutterEngine)
		flutterEngine
			.platformViewsController
			.registry
			.registerViewFactory("engine/renderer", EngineRendererViewFactory(lifecycle))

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

		gamepad = GamepadInput(this, flutterEngine.dartExecutor.binaryMessenger)
		val workshop = WorkshopStore.from(this)
		val controlsChannel = MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "engine/controls")
		com.example.cylinderworks.engine.EngineControlRegistry.setPartPickListener { part ->
			runOnUiThread {
				controlsChannel.invokeMethod("partPicked", mapOf("part" to part))
			}
		}
		controlsChannel
			.setMethodCallHandler { call, result ->
				// Workshop data is available before the platform view attaches.
				when (call.method) {
					"getWorkshop" -> {
						workshop.get { result.success(it) }
						return@setMethodCallHandler
					}
					"saveWorkshop" -> {
						val data = (call.arguments as? Map<*, *>)?.get("data") as? String
						com.example.cylinderworks.engine.EngineControlRegistry.current()?.flush()
						workshop.save(data) { result.success(it) }
						return@setMethodCallHandler
					}
				}
				val controller = com.example.cylinderworks.engine.EngineControlRegistry.current()
				if (controller == null) {
					result.success(null)
					return@setMethodCallHandler
				}
				if (call.method == "setThrottle" || call.method == "setBrake") {
					val args = call.arguments as? Map<*, *>
					val throttle = call.method == "setThrottle"
					if (args != null && args.containsKey("generation")) {
						gamepad?.pedal(throttle, args, lifecycle.currentState == androidx.lifecycle.Lifecycle.State.RESUMED)
						result.success(null)
						return@setMethodCallHandler
					}
					gamepad?.beforeTouch(throttle)
				} else if (call.method == "setPaused" && call.argument<Boolean>("paused") == true) {
					// Release while the core still accepts brake changes.
					gamepad?.cancel()
				}
				when (call.method) {
					"setEngine" -> {
						controller.setEngine((call.argument<Number>("engineId") ?: 0).toInt())
						result.success(controller.controls())
					}
					"setIdle" -> {
						val mechanical = call.argument<Boolean>("mechanical")
						val screw = call.argument<Number>("screw")?.toDouble()
						if (mechanical == null || screw == null || screw !in 0.0..1.0) {
							result.error("invalid_argument", "Expected mechanical mode and screw in 0..1", null)
						} else {
							controller.setIdle(mechanical, screw)
							result.success(controller.controls())
						}
					}
					"setAssembled" -> {
						call.argument<Boolean>("assembled")?.let { controller.setAssembled(it) }
						result.success(controller.controls())
					}
					"setThrottle" -> {
						val demand = (call.argument<Number>("demand") ?: 0).toFloat()
						val epoch = (call.argument<Number>("epoch") ?: -1).toInt()
						if (demand <= 0f || lifecycle.currentState == androidx.lifecycle.Lifecycle.State.RESUMED) {
							controller.setThrottle(demand, epoch)
						}
						result.success(null) // snapshots stay on the telemetry clock
					}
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
					"setConfig" -> {
						val keys = listOf(
							"bore", "stroke", "rod", "compression",
							"exhaustTiming", "transferTiming", "reedLift"
						)
						val values = keys.map {
							call.argument<Number>(it)?.toDouble()?.takeIf { value -> value.isFinite() }
						}
						if (values.any { it == null }) {
							result.error(
								"invalid_argument",
								"Expected finite bore, stroke, rod, compression, exhaustTiming, transferTiming and reedLift",
								null
							)
						} else {
							val v = values.map { it!! }
							val cylinders = (call.argument<Number>("cylinders") ?: 1).toInt()
							val mps = call.argument<Number>("maxMeanPistonSpeed")
								?.toDouble()?.takeIf { it.isFinite() } ?: 21.0
							val pipe = call.argument<Number>("pipeLength")
								?.toDouble()?.takeIf { it.isFinite() } ?: 0.0
							controller.setConfig(
								v[0], v[1], v[2], v[3], v[4], v[5], v[6], cylinders, mps, pipe,
							)
							result.success(controller.controls())
						}
					}
					"setTune" -> {
						val tune = EngineTune.fromMap(call.arguments as? Map<*, *>)
						if (tune == null) {
							result.error("invalid_argument", "Expected seven finite tune values", null)
						} else {
							result.success(controller.setTune(tune))
						}
					}
					"setBrake", "setPull" -> {
						val args = call.arguments as? Map<*, *>
						val nm = (args?.get("nm") as? Number)?.toDouble()
						val active = args?.get("active") as? Boolean
						if (nm == null || !nm.isFinite()) {
							result.error("invalid_argument", "Expected finite nm", null)
						} else if (call.method == "setBrake") {
							controller.setBrake(nm)
							result.success(controller.controls())
						} else if (active != null) {
							controller.setPull(active, nm)
							result.success(controller.controls())
						} else {
							result.error("invalid_argument", "Expected boolean active", null)
						}
					}
					"rebuild" -> {
						controller.rebuild()
						result.success(controller.controls())
					}
					"setHealth" -> {
						val wear = call.argument<Number>("wear")?.toDouble()
						val fouling = call.argument<Number>("fouling")?.toDouble()
						val knocks = call.argument<Number>("knocks")?.toInt()
						val knockDamage = call.argument<Number>("knockDamage")?.toDouble()
						val overRevDamage = call.argument<Number>("overRevDamage")?.toDouble()
						val heatDamage = call.argument<Number>("heatDamage")?.toDouble()
						if (wear == null || fouling == null || knocks == null || knockDamage == null ||
							overRevDamage == null || heatDamage == null ||
							!wear.isFinite() || !fouling.isFinite() || !knockDamage.isFinite() ||
							!overRevDamage.isFinite() || !heatDamage.isFinite()) {
							result.error("invalid_argument", "Expected finite health measurements", null)
						} else {
							controller.setHealth(
								wear, fouling, knocks, knockDamage, overRevDamage, heatDamage
							)
							result.success(controller.controls())
						}
					}
					"setCylinderHealth" -> {
						val slot = (call.argument<Number>("slot") ?: 0).toInt()
						val wear = call.argument<Number>("wear")?.toDouble()
						val fouling = call.argument<Number>("fouling")?.toDouble()
						val knocks = call.argument<Number>("knocks")?.toInt()
						val knockDamage = call.argument<Number>("knockDamage")?.toDouble()
						val overRevDamage = call.argument<Number>("overRevDamage")?.toDouble()
						val heatDamage = call.argument<Number>("heatDamage")?.toDouble()
						if (wear == null || fouling == null || knocks == null || knockDamage == null ||
							overRevDamage == null || heatDamage == null ||
							!wear.isFinite() || !fouling.isFinite() || !knockDamage.isFinite() ||
							!overRevDamage.isFinite() || !heatDamage.isFinite()) {
							result.error("invalid_argument", "Expected finite health measurements", null)
						} else {
							controller.setCylinderHealth(
								slot, wear, fouling, knocks, knockDamage, overRevDamage, heatDamage
							)
							result.success(controller.controls())
						}
					}
					"setFocusCylinder" -> {
						controller.setFocusCylinder((call.argument<Number>("slot") ?: 0).toInt())
						result.success(controller.controls())
					}
					"setCylinderAngleDegrees" -> {
						val slot = (call.argument<Number>("slot") ?: 0).toInt()
						val degrees = (call.argument<Number>("degrees") ?: 0).toFloat()
						controller.setCylinderAngleDegrees(slot, degrees)
						result.success(controller.controls())
					}
					"setPaused" -> {
						val paused = call.argument<Boolean>("paused") ?: false
						controller.setPaused(paused)
						result.success(controller.controls())
					}
					"setAudioEnabled" -> {
						val enabled = call.argument<Boolean>("enabled")
						if (enabled == null) {
							result.error("invalid_argument", "enabled is required", null)
						} else {
							controller.setAudioEnabled(enabled)
							result.success(controller.controls())
						}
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
					"setViewportInsets" -> {
						controller.setViewportInsets(
							(call.argument<Number>("left") ?: 0.0).toFloat(),
							(call.argument<Number>("top") ?: 0.0).toFloat(),
							(call.argument<Number>("right") ?: 0.0).toFloat(),
							(call.argument<Number>("bottom") ?: 0.0).toFloat()
						)
						result.success(controller.controls())
					}
					"setClipZ" -> {
						controller.setClipZ((call.argument<Number>("z") ?: 2.0).toFloat())
						result.success(controller.controls())
					}
					"handCrank" -> {
						controller.handCrank((call.argument<Number>("deltaDeg") ?: 0.0).toFloat())
						result.success(controller.controls())
					}
					"pickPart" -> {
						val part = controller.pickPart(
							(call.argument<Number>("nx") ?: -1.0).toFloat(),
							(call.argument<Number>("ny") ?: -1.0).toFloat()
						)
						result.success(part)
					}
					"setSelection" -> {
						controller.setSelection(
							(call.argument<Number>("part") ?: -1).toInt(),
							(call.argument<Number>("cylinder") ?: 0).toInt(),
							(call.argument<Number>("group") ?: 0).toInt()
						)
						result.success(controller.controls())
					}
					"benchCommand" -> {
						val json = (call.arguments as? Map<*, *>)?.get("json") as? String
						if (json == null) result.error("invalid_argument", "Expected JSON string", null)
						else result.success(controller.benchCommand(json))
					}
					"benchFocus" -> {
						val args = call.arguments as? Map<*, *>
						val target = args?.get("target") as? Int
						val animate = args?.get("animate") as? Boolean
						if (target == null || animate == null) {
							result.error("invalid_argument", "Expected integer target and boolean animate", null)
						} else {
							controller.benchFocus(target, animate)
							result.success(null)
						}
					}
					"setAssemblyJson" -> {
						val json = call.argument<String>("json") ?: "{}"
						result.success(controller.setAssemblyJson(json))
					}
					"getAssemblyJson" -> result.success(controller.getAssemblyJson())
					"servicePart" -> {
						controller.servicePart((call.argument<Number>("action") ?: 0).toInt())
						result.success(controller.controls())
					}
					"runShopDiagnostics" -> result.success(controller.runShopDiagnostics())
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
