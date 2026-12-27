package com.example.cylinderworks.engine

import android.content.SharedPreferences
import java.util.concurrent.Executors

// Keep potentially large JSON out of the frequently rewritten health preferences.
// Serialize reads and commits off the platform thread, even across view recreation.
internal class WorkshopStore(private val preferences: SharedPreferences) {
    private companion object {
        const val MAX_BYTES = 512 * 1024
        val io = Executors.newSingleThreadExecutor()
    }

    private fun fits(data: String) = data.length <= MAX_BYTES && data.toByteArray().size <= MAX_BYTES

    fun get(reply: (String) -> Unit) {
        io.execute {
            val data = runCatching { preferences.getString("data", "") }.getOrNull()
            reply(data?.takeIf(::fits).orEmpty())
        }
    }

    fun save(data: String?, reply: (Boolean) -> Unit) {
        if (data == null || data.length > MAX_BYTES) {
            reply(false)
            return
        }
        io.execute {
            val saved = fits(data) && runCatching {
                preferences.edit().putString("data", data).commit()
            }.getOrDefault(false)
            reply(saved)
        }
    }
}

data class EngineTune(
    val carbMm: Double,
    val pilotPct: Double,
    val mainPct: Double,
    val advanceDeg: Double,
    val flywheelKg: Double,
    val reedPct: Double,
    val coolingPct: Double,
) {
    companion object {
        fun fromMap(values: Map<*, *>?): EngineTune? = read { key ->
            (values?.get(key) as? Number)?.toDouble()
        }

        internal fun read(get: (String) -> Double?): EngineTune? {
            fun value(key: String) = get(key)?.takeIf { it.isFinite() }
            return EngineTune(
                value("carbMm") ?: return null,
                value("pilotPct") ?: return null,
                value("mainPct") ?: return null,
                value("advanceDeg") ?: return null,
                value("flywheelKg") ?: return null,
                value("reedPct") ?: return null,
                value("coolingPct") ?: return null,
            )
        }
    }
}

/**
 * Persists the configured two-stroke dimensions, tune and each engine's wear/damage
 * in the app's "engine" preferences file. Doubles use exact round-trip strings
 * so a restored configuration stays identical to the native clamped values.
 */
internal class EngineStore(private val preferences: SharedPreferences) {
    data class Config(
        val bore: Double,
        val stroke: Double,
        val rod: Double,
        val compression: Double,
        val exhaustTiming: Double,
        val transferTiming: Double,
        val reedLift: Double,
        val cylinders: Int = 1,
        val maxMeanPistonSpeed: Double = 21.0,
        val pipeLength: Double = 0.0,
    )

    data class Health(
        val wear: Double = 0.0,
        val fouling: Double = 0.0,
        val knocks: Int = 0,
        val knockDamage: Double = 0.0,
        val overRevDamage: Double = 0.0,
        val heatDamage: Double = 0.0,
    )

    private val configKeys = listOf(
        "config.bore",
        "config.stroke",
        "config.rod",
        "config.compression",
        "config.exhaustTiming",
        "config.transferTiming",
        "config.reedLift",
    )

    fun loadConfig(): Config? {
        val values = configKeys.map { key ->
            val raw = preferences.getString(key, null) ?: return null
            raw.toDoubleOrNull()?.takeIf { it.isFinite() } ?: return null
        }
        // v0.10 builds saved no cylinder count; they stay single-cylinder.
        val cylinders = preferences.getString("config.cylinders", null)
            ?.toIntOrNull()?.coerceIn(1, 5) ?: 1
        // v0.12 builds have no MPS ceiling or pipe length; keep 21 m/s, auto pipe.
        val mps = preferences.getString("config.maxMeanPistonSpeed", null)
            ?.toDoubleOrNull()?.takeIf { it.isFinite() } ?: 21.0
        val pipe = preferences.getString("config.pipeLength", null)
            ?.toDoubleOrNull()?.takeIf { it.isFinite() } ?: 0.0
        return Config(
            values[0], values[1], values[2], values[3], values[4], values[5], values[6],
            cylinders, mps, pipe,
        )
    }

    fun saveConfig(config: Config) {
        preferences.edit()
            .putString("config.bore", config.bore.toString())
            .putString("config.stroke", config.stroke.toString())
            .putString("config.rod", config.rod.toString())
            .putString("config.compression", config.compression.toString())
            .putString("config.exhaustTiming", config.exhaustTiming.toString())
            .putString("config.transferTiming", config.transferTiming.toString())
            .putString("config.reedLift", config.reedLift.toString())
            .putString("config.cylinders", config.cylinders.coerceIn(1, 5).toString())
            .putString("config.maxMeanPistonSpeed", config.maxMeanPistonSpeed.toString())
            .putString("config.pipeLength", config.pipeLength.toString())
            .apply()
    }

    fun configFromSnapshot(snapshot: Map<String, Any?>): Config? {
        fun value(key: String): Double? =
            (snapshot[key] as? Number)?.toDouble()?.takeIf { it.isFinite() }
        return Config(
            value("configBore") ?: return null,
            value("configStroke") ?: return null,
            value("configRod") ?: return null,
            value("configCompression") ?: return null,
            value("configExhaustTiming") ?: return null,
            value("configTransferTiming") ?: return null,
            value("configReedLift") ?: return null,
            ((snapshot["configCylinders"] as? Number)?.toInt() ?: 1).coerceIn(1, 5),
            value("configMaxMeanPistonSpeed") ?: 21.0,
            value("configPipeLength") ?: 0.0,
        )
    }

    fun loadTune(): EngineTune? = EngineTune.read { key ->
        preferences.getString("tune.$key", null)?.toDoubleOrNull()
    }

    fun saveTune(tune: EngineTune) {
        preferences.edit()
            .putString("tune.carbMm", tune.carbMm.toString())
            .putString("tune.pilotPct", tune.pilotPct.toString())
            .putString("tune.mainPct", tune.mainPct.toString())
            .putString("tune.advanceDeg", tune.advanceDeg.toString())
            .putString("tune.flywheelKg", tune.flywheelKg.toString())
            .putString("tune.reedPct", tune.reedPct.toString())
            .putString("tune.coolingPct", tune.coolingPct.toString())
            .apply()
    }

    fun loadHealth(engineId: Int, slot: Int = 0): Health {
        val slotPrefix = "health.$engineId.$slot."
        val legacy = slot == 0 && preferences.contains("health.$engineId.wear") &&
            !preferences.contains(slotPrefix + "wear")
        val prefix = if (!legacy && (preferences.contains(slotPrefix + "wear") ||
                preferences.contains(slotPrefix + "knocks") || slot > 0)) {
            slotPrefix
        } else if (legacy) {
            "health.$engineId."
        } else {
            return Health()
        }
        fun unit(key: String): Double =
            preferences.getString(prefix + key, null)
                ?.toDoubleOrNull()
                ?.takeIf { it.isFinite() }
                ?.coerceIn(0.0, 1.0)
                ?: 0.0
        return Health(
            wear = unit("wear"),
            fouling = unit("fouling"),
            knocks = preferences.getInt(prefix + "knocks", 0).coerceAtLeast(0),
            knockDamage = unit("knockDamage"),
            overRevDamage = unit("overRevDamage"),
            heatDamage = unit("heatDamage"),
        )
    }

    fun saveHealth(engineId: Int, health: Health) = saveHealth(engineId, 0, health)

    fun saveHealth(engineId: Int, slot: Int, health: Health) {
        val prefix = "health.$engineId.$slot."
        preferences.edit()
            .putString(prefix + "wear", health.wear.coerceIn(0.0, 1.0).toString())
            .putString(prefix + "fouling", health.fouling.coerceIn(0.0, 1.0).toString())
            .putInt(prefix + "knocks", health.knocks.coerceAtLeast(0))
            .putString(prefix + "knockDamage", health.knockDamage.coerceIn(0.0, 1.0).toString())
            .putString(prefix + "overRevDamage", health.overRevDamage.coerceIn(0.0, 1.0).toString())
            .putString(prefix + "heatDamage", health.heatDamage.coerceIn(0.0, 1.0).toString())
            .apply()
    }
}
