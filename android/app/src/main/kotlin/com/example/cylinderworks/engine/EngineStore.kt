package com.example.cylinderworks.engine

import android.content.SharedPreferences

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
 * Read-only migration source for two-stroke builds. Four-stroke wear remains
 * in preferences, independent of the installed two-stroke workshop.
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

    fun loadTune(): EngineTune? = EngineTune.read { key ->
        preferences.getString("tune.$key", null)?.toDoubleOrNull()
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
